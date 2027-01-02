#include "app_library.h"
#include "core/i18n.h"
#include "core/library_categories.h"
#include "library_bytecode.h"
#include "shell/icon_batch.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <wincodec.h>
#include <imm.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace {

constexpr auto kLibraryClass = L"PrismDock.AppLibrary";
constexpr UINT MSG_CATALOG_READY = WM_APP + 101;
constexpr UINT MSG_ICONS_READY = WM_APP + 102;
constexpr double kCatalogRefreshSec = 180.0;

struct alignas(16) LibCB {
    float rect[4]{};
    float uvRect[4]{0.f, 0.f, 1.f, 1.f};
    float viewport[4]{};
    float fillColor[4]{};
    float borderColor[4]{};
    float shape[4]{};
    float clipRect[4]{};
    float extra[4]{};
    float glassParams[4]{};
    float pointerParams[4]{};
};
static_assert(sizeof(LibCB) == 160);

struct RectF {
    float x{}, y{}, w{}, h{};
    bool contains(float px, float py) const { return px >= x && py >= y && px <= x + w && py <= y + h; }
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float cx() const { return x + w * .5f; }
    float cy() const { return y + h * .5f; }
};

static RectF lerpRect(const RectF& a, const RectF& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t};
}

static wstring toLowerCopy(wstring s) {
    if (!s.empty())
        CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}

static bool containsAny(const wstring& text, std::initializer_list<const wchar_t*> needles) {
    if (text.empty())
        return false;
    for (auto n : needles)
        if (text.find(n) != wstring::npos)
            return true;
    return false;
}

static float sdSquircleCpu(float px, float py, float halfW, float halfH, float r, float n) {
    float h = std::min(halfW, halfH);
    float rn = std::min(r, h);
    float rr = rn;
    float effN = n;
    if (n > 2.01f && rn > 1e-4f && h > 1e-4f) {
        float k = 0.29289322f / std::max(1.f - std::exp2(-1.f / n), 1e-5f);
        if (rn * k <= h) {
            rr = rn * k;
        } else {
            rr = h;
            effN = std::max(2.f, -1.f / std::log2(std::max(1.f - 0.29289322f * (rn / h), 1e-4f)));
        }
    }
    float qx = std::fabs(px) - (halfW - rr);
    float qy = std::fabs(py) - (halfH - rr);
    float ox = std::max(qx, 0.f);
    float oy = std::max(qy, 0.f);
    if (std::min(ox, oy) > 1e-5f) {
        float invR = 1.f / std::max(rr, 1e-4f);
        float ux = ox * invR;
        float uy = oy * invR;
        float L = std::pow(std::pow(ux, effN) + std::pow(uy, effN), 1.f / effN);
        float invL = 1.f / std::max(L, 1e-5f);
        float gx = std::pow(ux * invL, effN - 1.f);
        float gy = std::pow(uy * invL, effN - 1.f);
        float gLen = std::max(std::hypot(gx, gy), 0.35f);
        return (L - 1.f) * rr / gLen;
    }
    return std::max(qx, qy) - rr;
}

static float sdSquircleWithNormalCpu(float px, float py, float halfW, float halfH, float r, float n,
                                     float& outNx, float& outNy) {
    float h = std::min(halfW, halfH);
    float rn = std::min(r, h);
    float rr = rn;
    float effN = n;
    if (n > 2.01f && rn > 1e-4f && h > 1e-4f) {
        float k = 0.29289322f / std::max(1.f - std::exp2(-1.f / n), 1e-5f);
        if (rn * k <= h) {
            rr = rn * k;
        } else {
            rr = h;
            effN = std::max(2.f, -1.f / std::log2(std::max(1.f - 0.29289322f * (rn / h), 1e-4f)));
        }
    }
    float sx = px < 0.f ? -1.f : 1.f;
    float sy = py < 0.f ? -1.f : 1.f;
    float qx = std::fabs(px) - (halfW - rr);
    float qy = std::fabs(py) - (halfH - rr);
    float ox = std::max(qx, 0.f);
    float oy = std::max(qy, 0.f);
    if (std::min(ox, oy) > 1e-5f && rr > 1e-4f) {
        float invR = 1.f / std::max(rr, 1e-4f);
        float ux = ox * invR;
        float uy = oy * invR;
        float L = std::pow(std::pow(ux, effN) + std::pow(uy, effN), 1.f / effN);
        float invL = 1.f / std::max(L, 1e-5f);
        float gx = std::pow(ux * invL, effN - 1.f);
        float gy = std::pow(uy * invL, effN - 1.f);
        float gLen = std::hypot(gx, gy);
        float invG = 1.f / std::max(gLen, 1e-6f);
        outNx = sx * gx * invG;
        outNy = sy * gy * invG;
        return (L - 1.f) * rr / std::max(gLen, 0.35f);
    }
    if (qx > qy) {
        outNx = sx;
        outNy = 0.f;
    } else {
        outNx = 0.f;
        outNy = sy;
    }
    return std::max(qx, qy) - rr;
}

struct PinyinAlias {
    const wchar_t* key;
    const wchar_t* alias;
};

static const PinyinAlias kAliases[] = {
    {L"微信", L"weixin wechat wx"},
    {L"企业微信", L"qiyeweixin wecom wxwork"},
    {L"钉钉", L"dingding dingtalk"},
    {L"飞书", L"feishu lark"},
    {L"腾讯会议", L"tengxunhuiyi wemeet tencent meeting"},
    {L"小红书", L"xiaohongshu xhs rednote"},
    {L"微博", L"weibo"},
    {L"网易云音乐", L"wangyiyun yinyue cloudmusic netease"},
    {L"网易邮箱", L"wangyiyouxiang mailmaster"},
    {L"百度网盘", L"baiduwangpan baidu netdisk"},
    {L"阿里云盘", L"aliyunpan aliyun drive"},
    {L"夸克", L"kuake quark"},
    {L"迅雷", L"xunlei thunder"},
    {L"向日葵", L"xiangrikui sunlogin"},
    {L"剪映", L"jianying capcut"},
    {L"哔哩哔哩", L"bilibili b站 bzhan"},
    {L"抖音", L"douyin tiktok"},
    {L"爱奇艺", L"aiqiyi iqiyi"},
    {L"腾讯视频", L"tengxunshipin qqlive"},
    {L"优酷", L"youku"},
    {L"酷狗", L"kugou"},
    {L"酷我", L"kuwo"},
    {L"画图", L"huatu paint mspaint"},
    {L"照片", L"zhaopian photos"},
    {L"截图", L"jietu snipping screenshot"},
    {L"记事本", L"jishiben notepad"},
    {L"计算器", L"jisuanqi calc calculator"},
    {L"日历", L"rili calendar"},
    {L"时钟", L"shizhong clock"},
    {L"设置", L"shezhi settings"},
    {L"控制面板", L"kongzhimianban control panel"},
    {L"任务管理器", L"renwuguanliqi taskmgr task manager"},
    {L"文件资源管理器", L"wenjianziyuanguanliqi explorer files"},
    {L"命令提示符", L"minglingtishifu cmd command prompt"},
    {L"终端", L"zhongduan terminal wt"},
    {L"火绒", L"huorong security"},
    {L"原神", L"yuanshen genshin"},
    {L"崩坏", L"benghuai honkai starrail"},
    {L"绝区零", L"juequling zzz"},
    {L"鸣潮", L"mingchao wuthering"},
    {L"黑神话", L"heishenhua blackmyth wukong"},
    {L"英雄联盟", L"yingxionglianmeng lol league"},
    {L"无畏契约", L"wuweiqiyue valorant"},
    {L"有道", L"youdao dict translate"},
    {L"欧路", L"oulu eudic"},
    {L"语雀", L"yuque"},
    {L"思源", L"siyuan"},
    {L"滴答清单", L"dida ticktick"},
    {L"福昕", L"fuxin foxit pdf"},
    {L"搜狗", L"sogou"},
    {L"火狐", L"huohu firefox"},
    {L"格式工厂", L"geshigongchang formatfactory"},
    {L"应用商店", L"yingyongshangdian store microsoft store"},
    {L"录音机", L"luyinji recorder"},
    {L"相机", L"xiangji camera"},
    {L"天气", L"tianqi weather"},
    {L"邮件", L"youjian mail"},
    {L"便笺", L"bianqian sticky notes"},
    {L"战网", L"zhanwang battlenet"},
    {L"米哈游", L"mihayou mihoyo hoyoplay"},
};

struct RuleEntry {
    AppLibrary::Category category;
    std::initializer_list<const wchar_t*> keywords;
};

// Tier 1: Built-in high-frequency rule table (evaluated in order for crisp disambiguation).
static const RuleEntry kHighFreqRules[] = {
    // Games first for specific titles/launchers that might contain generic words
    {AppLibrary::Category::Games,
     {L"steam",          L"epic games",      L"epicgames",       L"battle.net",     L"battlenet",
      L"战网",           L"ea app",          L"eadesktop",       L"origin",         L"ubisoft",
      L"uplay",          L"gog galaxy",      L"xbox",            L"wegame",         L"riot client",
      L"league of legends", L"英雄联盟",     L"valorant",        L"无畏契约",       L"genshin",
      L"原神",           L"honkai",          L"崩坏",            L"星穹铁道",       L"zenless",
      L"绝区零",         L"wuthering",       L"鸣潮",            L"mihoyo",         L"米哈游",
      L"hoyoplay",       L"minecraft",       L"hmcl",            L"pcl2",           L"prismlauncher",
      L"curseforge",     L"modrinth",        L"roblox",          L"terraria",       L"stardew",
      L"counter-strike", L"dota 2",          L"apex legends",    L"pubg",           L"overwatch",
      L"fortnite",       L"cyberpunk",       L"elden ring",      L"black myth",     L"黑神话",
      L"playnite",       L"retroarch",       L"dolphin emulator", L"pcsx2",         L"rpcs3",
      L"ryujinx",        L"yuzu",            L"ppsspp",          L"cemu",           L"bluestacks",
      L"mumu",           L"ldplayer",        L"雷电模拟器",      L"夜神",           L"cheat engine",
      L"wemod",          L"wallpaper engine", L"lossless scaling", L"geforce now",  L"永劫无间",
      L"逆水寒",         L"梦幻西游",        L"solitaire",       L"纸牌"}},

    // Developer & Terminal
    {AppLibrary::Category::Developer,
     {L"visual studio",  L"vscode",          L"code.exe",        L"cursor",         L"windsurf",
      L"antigravity",    L"trae",            L"zed",             L"devenv",         L"jetbrains",
      L"intellij",       L"pycharm",         L"webstorm",        L"clion",          L"goland",
      L"rider",          L"datagrip",        L"phpstorm",        L"rubymine",       L"android studio",
      L"fleet",          L"sublime text",    L"notepad++",       L"neovim",         L"gvim",
      L"emacs",          L"eclipse",         L"netbeans",        L"hbuilderx",      L"deveco",
      L"微信开发者工具", L"wechatdevtools",  L"apifox",          L"postman",        L"insomnia",
      L"bruno",          L"hoppscotch",      L"charles",         L"fiddler",        L"wireshark",
      L"proxyman",       L"reqable",         L"docker",          L"rancher",        L"podman",
      L"windows terminal", L"windowsterminal", L"wt.exe",        L"powershell",     L"pwsh",
      L"命令提示符",     L"command prompt",  L"cmd.exe",         L"git bash",       L"git gui",
      L"github desktop", L"gitkraken",       L"sourcetree",      L"tortoisegit",    L"tortoisesvn",
      L"mobaxterm",      L"xshell",          L"xftp",            L"finalshell",     L"tabby",
      L"windterm",       L"putty",           L"electerm",        L"warp",           L"alacritty",
      L"wezterm",        L"kitty",           L"navicat",         L"dbeaver",        L"heidisql",
      L"tableplus",      L"mongodb compass", L"pgadmin",         L"mysql workbench", L"redis",
      L"ssms",           L"sql server",      L"node.js",         L"python",         L"anaconda",
      L"miniconda",      L"idle (",          L"cmake",           L"msys2",          L"unity hub",
      L"unreal",         L"godot",           L"vmware",          L"virtualbox",     L"hyper-v",
      L"ubuntu",         L"debian",          L"arch linux",      L"kali linux",     L"wsl",
      L"dev home",       L"winmerge",        L"beyond compare",  L"hex editor",     L"010 editor",
      L"ida ",           L"ghidra",          L"x64dbg",          L"renderdoc"}},

    // Social & Messaging
    {AppLibrary::Category::Social,
     {L"wechat",         L"weixin",          L"微信",            L"企业微信",       L"wxwork",
      L"wecom",          L"tencent qq",      L"\\qq.exe",        L"qqnt",           L"tim",
      L"dingtalk",       L"钉钉",            L"feishu",          L"lark",           L"飞书",
      L"telegram",       L"discord",         L"slack",           L"microsoft teams", L"msteams",
      L"zoom",           L"腾讯会议",        L"wemeet",          L"skype",          L"whatsapp",
      L"signal",         L"kook",            L"kaiheila",        L"小红书",         L"微博",
      L"thunderbird",    L"outlook",         L"foxmail",         L"网易邮箱",       L"mailmaster",
      L"mailspring",     L"spark mail",      L"element",         L"viber",          L"messenger",
      L"邮件",           L"windowscommunicationsapps"}},

    // Browsers & Web / Network / Cloud Drives / Remote / Downloaders
    {AppLibrary::Category::Browser,
     {L"google chrome",  L"chrome.exe",      L"microsoft edge",  L"msedge",         L"firefox",
      L"火狐",           L"brave",           L"opera",           L"vivaldi",        L"arc browser",
      L"thebrowsercompany", L"tor browser",  L"cent browser",    L"360浏览器",      L"360se",
      L"360chrome",      L"qq浏览器",        L"qqbrowser",       L"夸克",           L"quark",
      L"搜狗浏览器",     L"yandex",          L"waterfox",        L"zen browser",    L"floorp",
      L"clash",          L"mihomo",          L"flclash",         L"v2rayn",         L"hiddify",
      L"sing-box",       L"nekoray",         L"nekobox",         L"shadowsocks",    L"wireguard",
      L"openvpn",        L"tailscale",       L"zerotier",        L"cloudflare warp", L"proton vpn",
      L"mullvad",        L"astrill",         L"watt toolkit",    L"steam++",        L"uu加速器",
      L"雷神加速器",     L"奇游",            L"迅游",            L"百度网盘",       L"baidunetdisk",
      L"阿里云盘",       L"alidrive",        L"onedrive",        L"dropbox",        L"google drive",
      L"icloud",         L"syncthing",       L"qbittorrent",     L"bitcomet",       L"utorrent",
      L"motrix",         L"internet download manager", L"idman", L"迅雷",           L"thunder",
      L"aria2",          L"free download manager", L"neatdm",    L"filezilla",      L"winscp",
      L"cyberduck",      L"向日葵",          L"sunlogin",        L"todesk",         L"anydesk",
      L"teamviewer",     L"parsec",          L"moonlight",       L"rustdesk",       L"mstsc",
      L"远程桌面",       L"remote desktop",  L"115浏览器",       L"115网盘"}},

    // Media & Creativity
    {AppLibrary::Category::Media,
     {L"potplayer",      L"vlc",             L"mpv",             L"mpc-hc",         L"mpc-be",
      L"kodi",           L"plex",            L"jellyfin",        L"emby",           L"qq影音",
      L"爱奇艺",         L"iqiyi",           L"腾讯视频",        L"qqlive",         L"优酷",
      L"youku",          L"芒果tv",          L"bilibili",        L"哔哩哔哩",       L"抖音",
      L"douyin",         L"tiktok",          L"youtube",         L"netflix",        L"twitch",
      L"disney+",        L"prime video",     L"spotify",         L"apple music",    L"itunes",
      L"网易云音乐",     L"cloudmusic",      L"qq音乐",          L"qqmusic",        L"酷狗",
      L"kugou",          L"酷我",            L"kuwo",            L"foobar2000",     L"musicbee",
      L"aimp",           L"listen1",         L"lx music",        L"洛雪音乐",       L"yesplaymusic",
      L"audacity",       L"photoshop",       L"illustrator",     L"premiere",       L"after effects",
      L"lightroom",      L"audition",        L"indesign",        L"media encoder",  L"creative cloud",
      L"affinity",       L"figma",           L"pixso",           L"mastergo",       L"canva",
      L"blender",        L"cinema 4d",       L"autodesk",        L"maya",           L"3ds max",
      L"zbrush",         L"houdini",         L"substance",       L"sketchup",       L"autocad",
      L"solidworks",     L"fusion 360",      L"freecad",         L"rhino",          L"kicad",
      L"davinci resolve", L"capcut",         L"剪映",            L"jianying",       L"filmora",
      L"万兴喵影",       L"obs studio",      L"obs64",           L"streamlabs",     L"handbrake",
      L"格式工厂",       L"formatfactory",   L"gimp",            L"krita",          L"inkscape",
      L"clip studio",    L"painttool sai",   L"aseprite",        L"paint.net",      L"mspaint",
      L"microsoft.paint", L"画图",           L"microsoft.photos", L"照片",          L"imageglass",
      L"honeyview",      L"bandiview",       L"xnview",          L"eagle",          L"pureref",
      L"billfish",       L"snipaste",        L"pixpin",          L"sharex",         L"flameshot",
      L"截图工具",       L"snipping tool",   L"screensketch",    L"screentogif",    L"bandicam",
      L"camtasia",       L"fl studio",       L"ableton",         L"cubase",         L"reaper",
      L"musescore",      L"voicemeeter",     L"zunevideo",       L"zunemusic",      L"media player",
      L"媒体播放器",     L"clipchamp",       L"电影和电视",      L"movies & tv"}},

    // Productivity & Office
    {AppLibrary::Category::Productivity,
     {L"microsoft word", L"winword",         L"microsoft excel", L"excel.exe",      L"powerpoint",
      L"powerpnt",       L"onenote",         L"publisher",       L"msaccess",       L"visio",
      L"microsoft 365",  L"office",          L"wps",             L"libreoffice",    L"openoffice",
      L"onlyoffice",     L"notion",          L"obsidian",        L"logseq",         L"typora",
      L"语雀",           L"yuque",           L"思源",            L"siyuan",         L"wolai",
      L"flowus",         L"evernote",        L"印象笔记",        L"有道云笔记",     L"joplin",
      L"craft",          L"anytype",         L"xmind",           L"mindmaster",     L"gitmind",
      L"draw.io",        L"diagrams.net",    L"ticktick",        L"滴答清单",       L"todoist",
      L"microsoft to do", L"todos",          L"日历",            L"calendar",       L"计算器",
      L"calculator",     L"记事本",          L"notepad",         L"便笺",           L"sticky notes",
      L"时钟",           L"clock",           L"alarms",          L"acrobat",        L"foxit",
      L"福昕",           L"sumatrapdf",      L"pdf-xchange",     L"cajviewer",      L"calibre",
      L"zotero",         L"endnote",         L"mendeley",        L"noteexpress",    L"koodo reader",
      L"neat reader",    L"anki",            L"deepl",           L"eudic",          L"欧路词典",
      L"有道词典",       L"有道翻译",        L"goldendict",      L"grammarly",      L"texstudio",
      L"miro",           L"linear",          L"trello",          L"jira",           L"asana",
      L"airtable",       L"wordpad",         L"写字板",          L"journal"}},

    // System & Utilities
    {AppLibrary::Category::System,
     {L"设置",           L"settings",        L"control panel",   L"控制面板",       L"file explorer",
      L"文件资源管理器", L"explorer.exe",    L"directory opus",  L"onecommander",   L"total commander",
      L"listary",        L"everything",      L"flow launcher",   L"powertoys",      L"utools",
      L"任务管理器",     L"task manager",    L"taskmgr",         L"process explorer", L"system informer",
      L"microsoft store", L"windowsstore",   L"应用商店",        L"windows security", L"sechealthui",
      L"安全中心",       L"7-zip",           L"7zfm",            L"winrar",         L"bandizip",
      L"peazip",         L"nanazip",         L"ccleaner",        L"bleachbit",      L"geek",
      L"hibit",          L"spacesniffer",    L"wiztree",         L"treesize",       L"cpu-z",
      L"gpu-z",          L"hwinfo",          L"crystaldisk",     L"aida64",         L"core temp",
      L"afterburner",    L"fan control",     L"openrgb",         L"signalrgb",      L"armoury crate",
      L"g-helper",       L"lenovo vantage",  L"razer synapse",   L"logitech",       L"g hub",
      L"icue",           L"steelseries",     L"nvidia",          L"geforce experience", L"amd software",
      L"intel graphics", L"rufus",           L"ventoy",          L"etcher",         L"diskgenius",
      L"minitool",       L"aomei",           L"easeus",          L"macrium",        L"recuva",
      L"keepass",        L"bitwarden",       L"1password",       L"enpass",         L"lastpass",
      L"ditto",          L"ecopaste",        L"copyq",           L"autohotkey",     L"quicker",
      L"translucenttb",  L"explorerpatcher", L"startallback",    L"windhawk",       L"prismdock",
      L"rainmeter",      L"twinkle tray",    L"monitorian",      L"f.lux",          L"输入法",
      L"火绒",           L"360安全",         L"电脑管家",        L"malwarebytes",   L"kaspersky",
      L"sandboxie",      L"localsend",       L"quick share",     L"kde connect",    L"phone link",
      L"yourphone",      L"手机连接",        L"录音机",          L"sound recorder", L"相机",
      L"camera",         L"天气",            L"weather",         L"地图",           L"maps",
      L"quicklook",      L"eartrumpet",      L"trafficmonitor",  L"regedit",        L"注册表"}},
};

static void scanStartMenuDir(const fs::path& root,
                             std::unordered_map<wstring, wstring>& folderByStem,
                             std::unordered_map<wstring, wstring>& folderByTarget) {
    if (root.empty() || !fs::exists(root))
        return;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> persist;
    bool hasLink = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                              IID_PPV_ARGS(&link))) &&
                   SUCCEEDED(link.As(&persist));

    std::error_code ec;
    auto opts = fs::directory_options::skip_permission_denied;
    for (fs::recursive_directory_iterator it(root, opts, ec), end; it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        if (it.depth() > 3) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec))
            continue;
        auto ext = toLowerCopy(it->path().extension().wstring());
        if (ext != L".lnk" && ext != L".url")
            continue;
        auto relParent = it->path().parent_path().lexically_relative(root).wstring();
        if (relParent.empty() || relParent == L".")
            continue;
        auto folderLower = toLowerCopy(relParent);
        auto stemLower = toLowerCopy(it->path().stem().wstring());
        if (!stemLower.empty())
            folderByStem.try_emplace(stemLower, folderLower);
        if (hasLink && ext == L".lnk") {
            if (SUCCEEDED(persist->Load(it->path().c_str(), STGM_READ))) {
                wchar_t target[MAX_PATH]{};
                if (SUCCEEDED(link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) && target[0]) {
                    auto tLower = toLowerCopy(target);
                    folderByTarget.try_emplace(tLower, folderLower);
                    auto fname = toLowerCopy(fs::path(target).filename().wstring());
                    if (!fname.empty())
                        folderByTarget.try_emplace(fname, folderLower);
                }
            }
        }
    }
}

static void collectStartMenuFolders(std::unordered_map<wstring, wstring>& folderByStem,
                                    std::unordered_map<wstring, wstring>& folderByTarget) {
    for (auto folderId : {FOLDERID_CommonPrograms, FOLDERID_Programs}) {
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(folderId, 0, nullptr, &path)) && path) {
            scanStartMenuDir(path, folderByStem, folderByTarget);
            CoTaskMemFree(path);
        }
    }
}

} // namespace

// ============================================================================
// Pure helper methods (classification, noise filtering, fuzzy search, icon)
// ============================================================================

const wchar_t* AppLibrary::categoryKey(Category category) {
    static constexpr const wchar_t* kNames[] = {
        L"社交与通讯", L"浏览与网络", L"效率与办公", L"开发与终端",
        L"影音与创作", L"游戏与娱乐", L"系统与工具", L"其他",
    };
    int idx = std::clamp(int(category), 0, int(Category::Count) - 1);
    return kNames[idx];
}

bool AppLibrary::isNoiseApp(const wstring& name, const wstring& path, const wstring& targetPath) {
    return library_categories::isNoiseApp(name, path, targetPath);
}

AppLibrary::Category AppLibrary::classifyApp(const wstring& name, const wstring& path,
                                             const wstring& targetPath, const wstring& startMenuFolder,
                                             bool isSteam) {
    if (isSteam || toLowerCopy(path).starts_with(L"steam://"))
        return Category::Games;

    wstring n = toLowerCopy(name);
    wstring p = toLowerCopy(path);
    wstring t = toLowerCopy(targetPath);
    wstring f = toLowerCopy(startMenuFolder);

    wstring combined = n + L" " + t + L" " + p;

    // Tier 1: High-frequency built-in rule table
    // Exact short-token handling for "qq" / "yy" / "git" / "obs" so they don't false-match substrings
    if (n == L"qq" || n == L"tim" || n == L"yy" || n == L"line" || n == L"mail")
        return Category::Social;
    if (n == L"git" || n == L"cmd" || n == L"wsl" || n == L"vim" || n == L"nvim" || n == L"code")
        return Category::Developer;
    if (n == L"obs" || n == L"vlc" || n == L"mpv" || n == L"arc")
        return n == L"arc" ? Category::Browser : Category::Media;
    if (n == L"word" || n == L"excel" || n == L"wps")
        return Category::Productivity;

    for (const auto& rule : kHighFreqRules) {
        if (containsAny(combined, rule.keywords))
            return rule.category;
    }

    // Tier 2: Start Menu folder path & Steam/game launcher path detection
    wstring pathAndFolder = f + L" " + t;
    if (containsAny(pathAndFolder, {L"steamapps", L"epic games", L"riot games", L"ubisoft", L"battlenet",
                                    L"battle.net", L"wegame", L"games", L"游戏", L"娱乐", L"emulator",
                                    L"模拟器", L"hoyoverse", L"mihoyo"}))
        return Category::Games;
    if (containsAny(f, {L"jetbrains", L"visual studio", L"python", L"git", L"node", L"sdk", L"dev",
                        L"开发", L"编程", L"终端", L"database", L"数据库", L"vmware", L"virtualbox",
                        L"docker", L"mingw", L"msys", L"cmake", L"android"}))
        return Category::Developer;
    if (containsAny(f, {L"adobe", L"autodesk", L"blender", L"obs", L"video", L"audio", L"music", L"photo",
                        L"design", L"media", L"影音", L"视频", L"音乐", L"图像", L"设计", L"创作",
                        L"绘图", L"剪辑", L"播放"}))
        return Category::Media;
    if (containsAny(f, {L"office", L"wps", L"pdf", L"note", L"笔记", L"办公", L"效率", L"文档",
                        L"dict", L"词典", L"翻译", L"mind", L"思维导图"}))
        return Category::Productivity;
    if (containsAny(f, {L"社交", L"通讯", L"聊天", L"mail", L"邮箱", L"会议", L"im\\"}))
        return Category::Social;
    if (containsAny(f, {L"browser", L"浏览器", L"network", L"网络", L"vpn", L"proxy", L"代理",
                        L"下载", L"download", L"网盘", L"cloud", L"remote", L"远程"}))
        return Category::Browser;
    if (containsAny(f, {L"system", L"系统", L"工具", L"util", L"tools", L"hardware", L"驱动", L"硬件",
                        L"安全", L"security", L"nvidia", L"amd", L"intel", L"logitech", L"razer",
                        L"asus", L"lenovo", L"accessories", L"附件", L"windows"}))
        return Category::System;

    // Tier 3: Fallback
    if (p.find(L"microsoft.windows") != wstring::npos || p.find(L"windows.") != wstring::npos ||
        t.find(L"\\windows\\system32\\") != wstring::npos || t.find(L"\\windows\\") != wstring::npos)
        return Category::System;

    return Category::Other;
}

wstring AppLibrary::buildSearchTokens(const wstring& displayName, const wstring& path,
                                      const wstring& targetPath) {
    wstring tokens = toLowerCopy(displayName);
    if (!targetPath.empty()) {
        auto stem = toLowerCopy(fs::path(targetPath).stem().wstring());
        if (!stem.empty() && tokens.find(stem) == wstring::npos)
            tokens += L" " + stem;
    }
    if (!path.empty()) {
        if (path.starts_with(apps)) {
            auto aumid = toLowerCopy(path.substr(apps.size()));
            tokens += L" " + aumid;
        } else if (path.starts_with(L"steam://")) {
            tokens += L" steam";
        } else {
            auto stem = toLowerCopy(fs::path(path).stem().wstring());
            if (!stem.empty() && tokens.find(stem) == wstring::npos)
                tokens += L" " + stem;
        }
    }
    for (const auto& entry : kAliases) {
        if (tokens.find(entry.key) != wstring::npos) {
            tokens += L" ";
            tokens += entry.alias;
        }
    }
    return tokens;
}

int AppLibrary::fuzzyScore(const wstring& query, const wstring& displayName, const wstring& searchTokens) {
    auto q = toLowerCopy(query);
    // Trim surrounding whitespace
    size_t first = q.find_first_not_of(L" \t");
    if (first == wstring::npos)
        return 1;
    q = q.substr(first, q.find_last_not_of(L" \t") - first + 1);

    auto name = toLowerCopy(displayName);
    if (name == q)
        return 2000;
    if (name.starts_with(q))
        return 1400 - int(std::min<size_t>(name.size(), 200));
    if (auto pos = name.find(q); pos != wstring::npos) {
        bool wordStart = pos == 0 || name[pos - 1] == L' ' || name[pos - 1] == L'-' || name[pos - 1] == L'_';
        return (wordStart ? 1150 : 950) - int(std::min<size_t>(pos, 150));
    }

    if (auto pos = searchTokens.find(q); pos != wstring::npos) {
        bool wordStart = pos == 0 || searchTokens[pos - 1] == L' ' || searchTokens[pos - 1] == L'.' ||
                         searchTokens[pos - 1] == L'_' || searchTokens[pos - 1] == L'-';
        return (wordStart ? 820 : 680) - int(std::min<size_t>(pos, 150));
    }

    // Subsequence fuzzy match (skipping spaces in query)
    auto scoreSubseq = [&](const wstring& hay, int base) -> int {
        size_t qi = 0;
        int score = base;
        int consecutive = 0;
        size_t firstHit = wstring::npos;
        for (size_t hi = 0; hi < hay.size() && qi < q.size(); ++hi) {
            while (qi < q.size() && q[qi] == L' ')
                ++qi;
            if (qi >= q.size())
                break;
            if (hay[hi] == q[qi]) {
                if (firstHit == wstring::npos)
                    firstHit = hi;
                bool boundary = hi == 0 || hay[hi - 1] == L' ' || hay[hi - 1] == L'-' ||
                                hay[hi - 1] == L'_' || hay[hi - 1] == L'.';
                score += 18 + consecutive * 14 + (boundary ? 24 : 0);
                ++consecutive;
                ++qi;
            } else {
                consecutive = 0;
            }
        }
        while (qi < q.size() && q[qi] == L' ')
            ++qi;
        if (qi < q.size())
            return 0;
        if (firstHit != wstring::npos)
            score -= int(std::min<size_t>(firstHit, 80));
        return std::max(1, score);
    };

    int s1 = scoreSubseq(name, 420);
    int s2 = scoreSubseq(searchTokens, 260);
    return std::max(s1, s2);
}

// ============================================================================
// Liquid Glass App Library Dock Entry Icon (real app icons inside glass capsule)
// ============================================================================

namespace {

struct DecodedMiniIcon {
    vector<BYTE> bgra; // Premultiplied 32bpp BGRA
    int w = 0, h = 0;
};

static bool decodeRealAppIcon(IWICImagingFactory* wic, HICON hicon, bool squircle, DecodedMiniIcon& out) {
    if (!wic || !hicon)
        return false;
    ComPtr<IWICBitmap> bmp;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateBitmapFromHICON(hicon, &bmp)) ||
        FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(bmp.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)))
        return false;

    UINT rawW = 0, rawH = 0;
    conv->GetSize(&rawW, &rawH);
    if (rawW == 0 || rawH == 0)
        return false;

    vector<BYTE> raw(size_t(rawW) * rawH * 4);
    if (FAILED(conv->CopyPixels(nullptr, rawW * 4, UINT(raw.size()), raw.data())))
        return false;

    // Tightly crop excessive transparent borders while preserving 1:1 square framing
    int minX = int(rawW), minY = int(rawH), maxX = -1, maxY = -1;
    for (UINT y = 0; y < rawH; ++y) {
        for (UINT x = 0; x < rawW; ++x) {
            if (raw[(size_t(y) * rawW + x) * 4 + 3] >= 16) {
                minX = std::min(minX, int(x));
                maxX = std::max(maxX, int(x));
                minY = std::min(minY, int(y));
                maxY = std::max(maxY, int(y));
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return false;

    int bw = maxX - minX + 1;
    int bh = maxY - minY + 1;
    int side = std::max(bw, bh);
    int margin = std::max(1, side / 28);
    int cropSide = std::min(int(std::max(rawW, rawH)), side + margin * 2);

    if (cropSide < int(std::min(rawW, rawH)) * 9 / 10) {
        int cx = (minX + maxX) / 2;
        int cy = (minY + maxY) / 2;
        int sx0 = cx - cropSide / 2;
        int sy0 = cy - cropSide / 2;
        vector<BYTE> cropped(size_t(cropSide) * cropSide * 4, 0);
        for (int y = 0; y < cropSide; ++y) {
            int sy = sy0 + y;
            if (sy < 0 || sy >= int(rawH))
                continue;
            for (int x = 0; x < cropSide; ++x) {
                int sx = sx0 + x;
                if (sx < 0 || sx >= int(rawW))
                    continue;
                size_t dst = (size_t(y) * cropSide + x) * 4;
                size_t src = (size_t(sy) * rawW + sx) * 4;
                cropped[dst + 0] = raw[src + 0];
                cropped[dst + 1] = raw[src + 1];
                cropped[dst + 2] = raw[src + 2];
                cropped[dst + 3] = raw[src + 3];
            }
        }
        out.bgra = std::move(cropped);
        out.w = cropSide;
        out.h = cropSide;
    } else {
        out.bgra = std::move(raw);
        out.w = int(rawW);
        out.h = int(rawH);
    }

    if (squircle)
        applySolidSquareSquircle(out.bgra.data(), UINT(out.w), UINT(out.h));
    return true;
}

// Premultiplied area-box filter for crisp downscaling into mini/micro slots without edge fringing.
static void sampleIconAreaPremul(const DecodedMiniIcon& img, float u0, float v0, float u1, float v1,
                                 float& outR, float& outG, float& outB, float& outA) {
    outR = outG = outB = outA = 0.f;
    if (img.w <= 0 || img.h <= 0 || u1 <= 0.f || v1 <= 0.f || u0 >= float(img.w) || v0 >= float(img.h))
        return;
    float x0 = std::clamp(u0, 0.f, float(img.w));
    float x1 = std::clamp(u1, 0.f, float(img.w));
    float y0 = std::clamp(v0, 0.f, float(img.h));
    float y1 = std::clamp(v1, 0.f, float(img.h));
    if (x1 <= x0 || y1 <= y0)
        return;

    int ix0 = std::clamp(int(std::floor(x0)), 0, img.w - 1);
    int ix1 = std::clamp(int(std::ceil(x1)) - 1, ix0, img.w - 1);
    int iy0 = std::clamp(int(std::floor(y0)), 0, img.h - 1);
    int iy1 = std::clamp(int(std::ceil(y1)) - 1, iy0, img.h - 1);

    float sumB = 0.f, sumG = 0.f, sumR = 0.f, sumA = 0.f, sumW = 0.f;
    for (int y = iy0; y <= iy1; ++y) {
        float wy = std::min(float(y + 1), y1) - std::max(float(y), y0);
        if (wy <= 0.f)
            continue;
        for (int x = ix0; x <= ix1; ++x) {
            float wx = std::min(float(x + 1), x1) - std::max(float(x), x0);
            if (wx <= 0.f)
                continue;
            float w = wx * wy;
            size_t idx = (size_t(y) * img.w + x) * 4;
            sumB += img.bgra[idx + 0] * w;
            sumG += img.bgra[idx + 1] * w;
            sumR += img.bgra[idx + 2] * w;
            sumA += img.bgra[idx + 3] * w;
            sumW += w;
        }
    }
    if (sumW > 1e-6f) {
        float inv = 1.f / (sumW * 255.f);
        outR = sumR * inv;
        outG = sumG * inv;
        outB = sumB * inv;
        outA = sumA * inv;
    }
}

static bool isFolderOrSpecialDockIcon(const integration::Icon& icon) {
    if (!icon || !icon->image)
        return true;
    const wstring& p = icon->path;
    if (p.empty() || _wcsicmp(p.c_str(), bin.c_str()) == 0 || _wcsicmp(p.c_str(), L"prism:app-library") == 0)
        return true;
    if (p.size() >= 6 && _wcsnicmp(p.c_str(), L"shell:", 6) == 0)
        return false; // UWP apps under shell:AppsFolder\... are real apps
    if (p.back() == L'\\' || p.back() == L'/')
        return true;
    auto dot = p.find_last_of(L'.');
    auto slash = p.find_last_of(L"\\/");
    if (dot == wstring::npos || (slash != wstring::npos && dot < slash)) {
        DWORD attr = GetFileAttributesW(p.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
            return true;
    }
    return false;
}

static integration::Icon renderGlassEntryIcon(IWICImagingFactory* wic, bool dark, bool squircleIcons,
                                              const std::array<HICON, 7>& appIcons, int appCount) {
    constexpr int S = 256;
    BITMAPINFO bi{{sizeof(BITMAPINFOHEADER), S, -S, 1, 32, BI_RGB}};
    RGBQUAD* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (!bmp) {
        DeleteDC(dc);
        return {};
    }

    // Decode up to 7 real app icons (3 big + 4 mini in bottom-right 2x2)
    std::array<DecodedMiniIcon, 7> decoded{};
    std::array<bool, 7> hasDecoded{};
    for (int i = 0; i < appCount && i < 7; ++i)
        hasDecoded[i] = decodeRealAppIcon(wic, appIcons[i], squircleIcons, decoded[i]);

    // Premultiplied float RGBA canvas
    vector<float> buf(size_t(S) * S * 4, 0.f);
    auto overPremul = [&](int x, int y, float sr, float sg, float sb, float sa) {
        if (sa <= 1e-6f)
            return;
        size_t idx = (size_t(y) * S + x) * 4;
        float inv = 1.f - std::clamp(sa, 0.f, 1.f);
        buf[idx + 0] = sr + buf[idx + 0] * inv;
        buf[idx + 1] = sg + buf[idx + 1] * inv;
        buf[idx + 2] = sb + buf[idx + 2] * inv;
        buf[idx + 3] = sa + buf[idx + 3] * inv;
    };
    auto overStraight = [&](int x, int y, float r, float g, float b, float a) {
        a = std::clamp(a, 0.f, 1.f);
        overPremul(x, y, r * a, g * a, b * a, a);
    };

    const float cx = S * 0.5f;
    const float cy = S * 0.5f;
    const float outerHalf = 114.f;
    const float outerR = outerHalf * 0.4474f; // Apple continuous squircle R = 0.2237 * side

    // Pass 1: Soft outer shadow + translucent Liquid Glass squircle base + inner bevel depth
    for (int y = 0; y < S; ++y) {
        float py = y + 0.5f;
        for (int x = 0; x < S; ++x) {
            float px = x + 0.5f;
            float nx = 0.f, ny = 0.f;
            float dOuter = sdSquircleWithNormalCpu(px - cx, py - cy, outerHalf, outerHalf, outerR, 3.25f, nx, ny);
            float cov = std::clamp(0.5f - dOuter, 0.f, 1.f);

            // Soft ambient drop shadow outside squircle
            if (cov < 1.f) {
                float dSh = sdSquircleCpu(px - cx, py - (cy + 4.8f), outerHalf, outerHalf, outerR, 3.25f);
                if (dSh > -1.5f) {
                    float fall = std::max(0.f, dSh) / 6.2f;
                    float sa = (dark ? 0.34f : 0.17f) * std::exp(-0.5f * fall * fall) * (1.f - cov);
                    overStraight(x, y, dark ? 0.01f : 0.06f, dark ? 0.02f : 0.10f, dark ? 0.04f : 0.18f, sa);
                }
            }

            if (cov <= 0.f)
                continue;

            float v = std::clamp((py - (cy - outerHalf)) / (2.f * outerHalf), 0.f, 1.f);
            float z = std::max(0.f, -dOuter);
            float inner = std::exp2(-z / 7.5f);
            float key = std::clamp(nx * -0.48f + ny * -0.877f, 0.f, 1.f);
            float counter = std::clamp(nx * 0.48f + ny * 0.877f, 0.f, 1.f);
            float upper = std::clamp(-ny, 0.f, 1.f);

            // Translucent glass body so Dock's live Liquid Glass shines through underneath
            float br = dark ? std::lerp(0.24f, 0.11f, v) : std::lerp(0.99f, 0.87f, v);
            float bg = dark ? std::lerp(0.27f, 0.13f, v) : std::lerp(0.995f, 0.90f, v);
            float bb = dark ? std::lerp(0.34f, 0.18f, v) : std::lerp(1.00f, 0.95f, v);

            // Subtle optical bevel shading & top-edge internal light catch
            float topGlow = (dark ? 0.14f : 0.10f) * std::pow(1.f - v, 2.4f);
            float bevelLight = inner * (0.14f * key + 0.07f * counter + 0.05f * upper);
            float bevelShade = inner * (dark ? 0.14f : 0.08f) * (1.f - key * 0.7f - counter * 0.3f);
            br = std::clamp(br * (1.f - bevelShade) + topGlow + bevelLight * 0.96f, 0.f, 1.f);
            bg = std::clamp(bg * (1.f - bevelShade) + topGlow + bevelLight * 0.99f, 0.f, 1.f);
            bb = std::clamp(bb * (1.f - bevelShade) + topGlow + bevelLight * 1.04f, 0.f, 1.f);

            float glassA = (dark ? std::lerp(0.46f, 0.36f, v) : std::lerp(0.58f, 0.44f, v)) * cov;
            overStraight(x, y, br, bg, bb, glassA);
        }
    }

    // Helper to draw a subtle frosted glass placeholder or recessed pocket
    auto drawFrostedSlot = [&](float scx, float scy, float half, float fillA, float rimA) {
        float sr = half * 0.4474f;
        int x0 = std::max(0, int(std::floor(scx - half - 3.f)));
        int x1 = std::min(S - 1, int(std::ceil(scx + half + 3.f)));
        int y0 = std::max(0, int(std::floor(scy - half - 3.f)));
        int y1 = std::min(S - 1, int(std::ceil(scy + half + 3.f)));
        for (int y = y0; y <= y1; ++y) {
            float py = y + 0.5f;
            for (int x = x0; x <= x1; ++x) {
                float px = x + 0.5f;
                float dOuter = sdSquircleCpu(px - cx, py - cy, outerHalf, outerHalf, outerR, 3.25f);
                float oCov = std::clamp(0.5f - dOuter, 0.f, 1.f);
                if (oCov <= 0.f)
                    continue;
                float nx = 0.f, ny = 0.f;
                float d = sdSquircleWithNormalCpu(px - scx, py - scy, half, half, sr, 3.25f, nx, ny);
                float cov = std::clamp(0.5f - d, 0.f, 1.f) * oCov;
                if (cov <= 0.f)
                    continue;
                float v = std::clamp((py - (scy - half)) / (2.f * half), 0.f, 1.f);
                float r = dark ? std::lerp(0.86f, 0.68f, v) : std::lerp(1.0f, 0.88f, v);
                float g = dark ? std::lerp(0.90f, 0.74f, v) : std::lerp(1.0f, 0.91f, v);
                float b = dark ? std::lerp(0.98f, 0.84f, v) : std::lerp(1.0f, 0.96f, v);
                overStraight(x, y, r, g, b, fillA * cov);
                float z = std::max(0.f, -d);
                float rim = (1.f - std::clamp(std::fabs(z - 0.85f) / 1.15f, 0.f, 1.f)) * cov;
                if (rim > 0.f) {
                    float key = std::clamp(nx * -0.45f + ny * -0.893f, 0.f, 1.f);
                    overStraight(x, y, 1.f, 1.f, 1.f, rim * rimA * (0.45f + 0.55f * key));
                }
            }
        }
    };

    // Helper to composite a real app icon with crisp area downsampling + soft contact shadow
    auto blitRealIcon = [&](int slotIdx, float scx, float scy, float size, bool micro) {
        float half = size * 0.5f;
        if (!hasDecoded[slotIdx]) {
            drawFrostedSlot(scx, scy, half, dark ? 0.22f : 0.34f, dark ? 0.30f : 0.50f);
            return;
        }
        const auto& img = decoded[slotIdx];
        float left = scx - half;
        float top = scy - half;
        float shOffY = micro ? 1.4f : 2.6f;
        float shAlpha = micro ? (dark ? 0.20f : 0.12f) : (dark ? 0.28f : 0.16f);

        int x0 = std::max(0, int(std::floor(left - 2.f)));
        int x1 = std::min(S - 1, int(std::ceil(left + size + 2.f)));
        int y0 = std::max(0, int(std::floor(top - 1.f)));
        int y1 = std::min(S - 1, int(std::ceil(top + size + shOffY + 2.f)));

        float scaleX = float(img.w) / size;
        float scaleY = float(img.h) / size;

        // Pass A: Soft contact shadow directly under the app icon
        for (int y = y0; y <= y1; ++y) {
            float py = y + 0.5f;
            float sy0 = (py - 0.5f - (top + shOffY)) * scaleY;
            float sy1 = (py + 0.5f - (top + shOffY)) * scaleY;
            if (sy1 <= 0.f || sy0 >= float(img.h))
                continue;
            for (int x = x0; x <= x1; ++x) {
                float px = x + 0.5f;
                float sx0 = (px - 0.5f - left) * scaleX;
                float sx1 = (px + 0.5f - left) * scaleX;
                if (sx1 <= 0.f || sx0 >= float(img.w))
                    continue;
                float dOuter = sdSquircleCpu(px - cx, py - cy, outerHalf, outerHalf, outerR, 3.25f);
                float oCov = std::clamp(0.5f - dOuter, 0.f, 1.f);
                if (oCov <= 0.f)
                    continue;
                float rr, gg, bb, aa;
                sampleIconAreaPremul(img, sx0, sy0, sx1, sy1, rr, gg, bb, aa);
                if (aa > 1e-4f)
                    overStraight(x, y, 0.02f, 0.04f, 0.08f, aa * shAlpha * oCov);
            }
        }

        // Pass B: Crisp area-filtered real app artwork
        for (int y = y0; y <= y1; ++y) {
            float py = y + 0.5f;
            float sy0 = (py - 0.5f - top) * scaleY;
            float sy1 = (py + 0.5f - top) * scaleY;
            if (sy1 <= 0.f || sy0 >= float(img.h))
                continue;
            for (int x = x0; x <= x1; ++x) {
                float px = x + 0.5f;
                float sx0 = (px - 0.5f - left) * scaleX;
                float sx1 = (px + 0.5f - left) * scaleX;
                if (sx1 <= 0.f || sx0 >= float(img.w))
                    continue;
                float dOuter = sdSquircleCpu(px - cx, py - cy, outerHalf, outerHalf, outerR, 3.25f);
                float oCov = std::clamp(0.5f - dOuter, 0.f, 1.f);
                if (oCov <= 0.f)
                    continue;
                float rr, gg, bb, aa;
                sampleIconAreaPremul(img, sx0, sy0, sx1, sy1, rr, gg, bb, aa);
                if (aa > 1e-4f)
                    overPremul(x, y, rr * oCov, gg * oCov, bb * oCov, aa * oCov);
            }
        }
    };

    // Pass 2: 3 large real app icons (top-left, top-right, bottom-left)
    constexpr float bigCenters[3][2] = {{78.f, 78.f}, {178.f, 78.f}, {78.f, 178.f}};
    constexpr float bigSize = 84.f;
    for (int i = 0; i < 3; ++i)
        blitRealIcon(i, bigCenters[i][0], bigCenters[i][1], bigSize, false);

    // Pass 3: Bottom-right recessed glass pocket + 2x2 real micro app icons (apps 3..6)
    drawFrostedSlot(178.f, 178.f, 42.f, dark ? 0.14f : 0.24f, dark ? 0.24f : 0.42f);
    constexpr float miniCenters[4][2] = {{158.f, 158.f}, {198.f, 158.f}, {158.f, 198.f}, {198.f, 198.f}};
    constexpr float miniSize = 35.f;
    for (int i = 0; i < 4; ++i)
        blitRealIcon(3 + i, miniCenters[i][0], miniCenters[i][1], miniSize, true);

    // Pass 4: Crisp Liquid Glass outer Fresnel rim & subtle top-left optical sheen over the capsule edge
    for (int y = 0; y < S; ++y) {
        float py = y + 0.5f;
        for (int x = 0; x < S; ++x) {
            float px = x + 0.5f;
            float nx = 0.f, ny = 0.f;
            float dOuter = sdSquircleWithNormalCpu(px - cx, py - cy, outerHalf, outerHalf, outerR, 3.25f, nx, ny);
            float cov = std::clamp(0.5f - dOuter, 0.f, 1.f);
            if (cov <= 0.f)
                continue;
            float z = std::max(0.f, -dOuter);
            float rim = (1.f - std::clamp(std::fabs(z - 1.35f) / 1.75f, 0.f, 1.f)) * cov;
            if (rim > 0.f) {
                float key = std::clamp(nx * -0.48f + ny * -0.877f, 0.f, 1.f);
                float counter = std::clamp(nx * 0.48f + ny * 0.877f, 0.f, 1.f);
                float glint = rim * ((dark ? 0.22f : 0.36f) + (dark ? 0.62f : 0.64f) * key * key +
                                     (dark ? 0.34f : 0.38f) * counter * counter);
                float rr = std::clamp(1.00f - 0.05f * key, 0.f, 1.f);
                float gg = 0.995f;
                float bb = std::clamp(0.98f + 0.04f * key, 0.f, 1.f);
                overStraight(x, y, rr, gg, bb, std::clamp(glint, 0.f, 0.95f));
            }
        }
    }

    // Write straight BGRA (WIC CreateBitmapFromHICON converts straight BGRA -> 32bppPBGRA)
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            size_t idx = (size_t(y) * S + x) * 4;
            float a = std::clamp(buf[idx + 3], 0.f, 1.f);
            BYTE ab = BYTE(std::clamp(std::round(a * 255.f), 0.f, 255.f));
            if (ab == 0) {
                bits[y * S + x] = {0, 0, 0, 0};
            } else {
                float invA = 255.f / std::max(a, 1e-5f);
                bits[y * S + x] = {BYTE(std::clamp(std::round(buf[idx + 2] * invA), 0.f, 255.f)),
                                   BYTE(std::clamp(std::round(buf[idx + 1] * invA), 0.f, 255.f)),
                                   BYTE(std::clamp(std::round(buf[idx + 0] * invA), 0.f, 255.f)), ab};
            }
        }
    }

    DeleteDC(dc);
    vector<BYTE> zeroMask(size_t((S + 7) / 8) * S, 0);
    HBITMAP mask = CreateBitmap(S, S, 1, 1, zeroMask.data());
    ICONINFO ii{TRUE, 0, 0, mask, bmp};
    auto asset = std::make_shared<integration::Asset>();
    asset->path = L"prism:app-library";
    asset->image = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(bmp);
    return asset;
}

} // namespace

// ============================================================================
// AppLibrary::Impl — D3D11 + DirectComposition Full-Screen Renderer & UI
// ============================================================================

struct AppLibrary::Impl {
    struct RT {
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
        int w{}, h{};
        void reset() {
            srv.Reset();
            rtv.Reset();
            tex.Reset();
            w = h = 0;
        }
    };

    struct IconTex {
        ComPtr<ID3D11ShaderResourceView> srv;
        int w{}, h{};
        bool lowRes = false;
    };

    struct TextKey {
        wstring text;
        int fontPx{};
        int weight{};
        int maxWidth{};
        UINT flags{};
        bool operator==(const TextKey&) const = default;
    };
    struct TextKeyHash {
        size_t operator()(const TextKey& k) const {
            size_t h = std::hash<wstring>{}(k.text);
            h ^= size_t(k.fontPx) * 2654435761u + (h << 6) + (h >> 2);
            h ^= size_t(k.weight) * 40503u + size_t(k.maxWidth) * 131u + size_t(k.flags);
            return h;
        }
    };
    struct TextTex {
        ComPtr<ID3D11ShaderResourceView> srv;
        int w{}, h{};
        int textWidth{};
    };

    struct CategoryGroup {
        wstring title;
        vector<int> appIndices;
    };

    struct SearchHit {
        int appIndex = -1;
        int score = 0;
    };

    enum class HoverKind : uint32_t { None = 0, MainIcon, MainMini, ModalApp, SearchApp, ClearBtn };
    struct HitResult {
        HoverKind kind = HoverKind::None;
        int primary = -1;   // category index (for MainIcon/MainMini) or app/search index
        int secondary = -1; // slot 0..2 for MainIcon
        bool onSearchBox = false;
        bool onModalPanel = false;
        bool onCardBody = false;
        int cardCategory = -1;
    };

    struct WorkerShared {
        std::atomic<bool> cancelled{false};
        std::mutex lock;
        vector<AppEntry> discovered;
        std::deque<std::pair<wstring, integration::Icon>> iconQueue;
        bool catalogComplete = false;
    };

    // Window & display state
    HWND hwnd{};
    HWND ownerDock{};
    HMONITOR monitor{};
    RECT monitorRect{};
    int width{}, height{};
    int hz = 60;
    float dpi = 1.f;
    bool dark = true;
    bool animate = true;
    bool squircleIcons = true;
    DockVisual visual{};
    bool visible = false;
    bool dismissing = false;
    bool contextMenuOpen = false;
    double openedAt = 0.;
    double lastTick = 0.;
    double nextFrame = 1e30;
    double caretOrigin = 0.;
    bool lastCaretVisible = true;
    Callbacks callbacks;

    // D3D11 + DirectComposition resources
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> dcompTarget;
    ComPtr<IDCompositionVisual> dcompVisual;
    ComPtr<ID3D11RenderTargetView> backRTV;
    ComPtr<ID3D11Texture2D> screenTex;
    ComPtr<ID3D11ShaderResourceView> screenSRV;
    RT blurHalf, blurQuarter, blurEighth;
    RT sceneRT, sceneHalf, sceneQuarter;
    ComPtr<ID3D11VertexShader> fullVS, quadVS;
    ComPtr<ID3D11PixelShader> kawaseDownPS, kawaseUpPS, backdropPS, compositePS, cardPS, glassPS, texPS;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blendPremul;
    ComPtr<ID3D11BlendState> blendReplace;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID3D11ShaderResourceView> searchGlyphSRV;
    struct EntryIconKey {
        bool dark = false;
        bool squircle = true;
        std::array<HICON, 7> icons{};
        int count = 0;
        bool operator==(const EntryIconKey&) const = default;
    };
    EntryIconKey entryIconKey{};
    integration::Icon entryIconCache;
    ComPtr<ID3D11ShaderResourceView> clearGlyphSRV;

    // Cached GPU icons & text
    std::unordered_map<wstring, IconTex> iconCache;
    std::unordered_map<TextKey, TextTex, TextKeyHash> textCache;
    float textCacheDpi = 0.f;

    // App catalog & worker state
    std::shared_ptr<WorkerShared> worker;
    vector<AppEntry> apps;
    vector<bool> appHidden;
    std::unordered_map<wstring, int> appByPath;
    vector<CategoryGroup> groups;
    library_categories::Overrides customOverrides;
    bool hasCustomFile = false;
    fs::file_time_type customFileMtime{};
    vector<SearchHit> searchHits;
    bool catalogLoaded = false;
    bool loading = false;
    double catalogTimestamp = -1e9;

    // Interactive state & Motion springs
    Motion openSpring{};
    Motion modalSpring{};
    Motion searchSpring{};
    vector<Motion> cardSprings;
    double dismissAt = 0.0;
    Motion mainScrollSpring{};
    Motion modalScrollSpring{};
    Motion searchScrollSpring{};
    float mainScrollGoal = 0.f, mainScrollMax = 0.f;
    float modalScrollGoal = 0.f, modalScrollMax = 0.f;
    float searchScrollGoal = 0.f, searchScrollMax = 0.f;

    int expandedGroup = -1;
    int lastExpandedGroup = -1;
    RectF expandedOriginRect{};

    wstring query;
    wstring imeComp;
    size_t caret = 0;
    bool selectAll = false;
    int searchSelected = 0;

    POINT mousePt{-10000, -10000};
    HitResult hoverHit{};
    std::unordered_map<uint64_t, Motion> hoverSprings;
    bool dirty = false;

    // Computed layout metrics (in physical pixels)
    struct Metrics {
        RectF searchBox{};
        RectF clearBtn{};
        float gridTop{};
        float gridBottom{};
        int cols = 4;
        float cardSize{};
        float colGap{};
        float rowGap{};
        float titleGap{};
        float titleH{};
        float gridLeft{};
        float mainContentH{};
        RectF modalPanel{};
        float modalHeaderY{};
        int modalCols = 5;
        float modalPadX{}, modalPadY{};
        float modalCellW{}, modalCellH{};
        float modalIconSize{};
        int searchCols = 6;
        float searchLeft{};
        float searchCellW{}, searchCellH{};
        float searchIconSize{};
    } m;

    ~Impl() {
        cancelWorker();
        destroyAll();
    }

    float px(float dip) const { return dip * dpi; }

    void cancelWorker() {
        if (worker) {
            worker->cancelled = true;
            worker.reset();
        }
    }

    void destroyGpu() {
        iconCache.clear();
        textCache.clear();
        searchGlyphSRV.Reset();
        clearGlyphSRV.Reset();
        sceneQuarter.reset();
        sceneHalf.reset();
        sceneRT.reset();
        blurEighth.reset();
        blurQuarter.reset();
        blurHalf.reset();
        screenSRV.Reset();
        screenTex.Reset();
        backRTV.Reset();
        dcompVisual.Reset();
        dcompTarget.Reset();
        comp.Reset();
        swap.Reset();
        blendReplace.Reset();
        blendPremul.Reset();
        sampler.Reset();
        cb.Reset();
        texPS.Reset();
        glassPS.Reset();
        cardPS.Reset();
        compositePS.Reset();
        backdropPS.Reset();
        kawaseUpPS.Reset();
        kawaseDownPS.Reset();
        quadVS.Reset();
        fullVS.Reset();
        ctx.Reset();
        dev.Reset();
        wic.Reset();
    }

    void destroyAll() {
        visible = false;
        dismissing = false;
        nextFrame = 1e30;
        destroyGpu();
        if (hwnd) {
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
    }

    bool createRT(RT& rt, int w, int h) {
        rt.reset();
        w = std::max(1, w);
        h = std::max(1, h);
        D3D11_TEXTURE2D_DESC td{};
        td.Width = UINT(w);
        td.Height = UINT(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&td, nullptr, &rt.tex)))
            return false;
        if (FAILED(dev->CreateRenderTargetView(rt.tex.Get(), nullptr, &rt.rtv)))
            return false;
        if (FAILED(dev->CreateShaderResourceView(rt.tex.Get(), nullptr, &rt.srv)))
            return false;
        rt.w = w;
        rt.h = h;
        return true;
    }

    ComPtr<ID3D11ShaderResourceView> createGlyphTexture(int size, auto&& pixelAlpha) {
        vector<BYTE> buf(size_t(size) * size * 4, 0);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                float a = std::clamp(pixelAlpha(x + .5f, y + .5f), 0.f, 1.f);
                BYTE v = BYTE(std::round(a * 255.f));
                size_t idx = (size_t(y) * size + x) * 4;
                buf[idx + 0] = v;
                buf[idx + 1] = v;
                buf[idx + 2] = v;
                buf[idx + 3] = v;
            }
        }
        D3D11_TEXTURE2D_DESC td{};
        td.Width = UINT(size);
        td.Height = UINT(size);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd{buf.data(), UINT(size * 4), 0};
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (SUCCEEDED(dev->CreateTexture2D(&td, &sd, &tex)))
            dev->CreateShaderResourceView(tex.Get(), nullptr, &srv);
        return srv;
    }

    void initGlyphTextures() {
        if (!searchGlyphSRV) {
            // Crisp 48x48 SDF magnifying glass
            searchGlyphSRV = createGlyphTexture(48, [](float x, float y) -> float {
                // Circle center (20, 20), radius 11.5, stroke half-width 1.85
                float dCircle = std::fabs(std::hypot(x - 20.f, y - 20.f) - 11.5f) - 1.85f;
                // Handle segment from (28.5, 28.5) to (38.5, 38.5)
                float ax = 28.5f, ay = 28.5f, bx = 38.5f, by = 38.5f;
                float pax = x - ax, pay = y - ay, bax = bx - ax, bay = by - ay;
                float t = std::clamp((pax * bax + pay * bay) / (bax * bax + bay * bay), 0.f, 1.f);
                float dHandle = std::hypot(pax - bax * t, pay - bay * t) - 2.0f;
                return std::clamp(.5f - std::min(dCircle, dHandle), 0.f, 1.f);
            });
        }
        if (!clearGlyphSRV) {
            // Crisp 48x48 SDF clear "×" inside a soft circle badge
            clearGlyphSRV = createGlyphTexture(48, [](float x, float y) -> float {
                float cx = 24.f, cy = 24.f;
                float dDisc = std::hypot(x - cx, y - cy) - 17.5f;
                float disc = std::clamp(.5f - dDisc, 0.f, 1.f);
                auto seg = [&](float ax, float ay, float bx, float by) {
                    float pax = x - ax, pay = y - ay, bax = bx - ax, bay = by - ay;
                    float t = std::clamp((pax * bax + pay * bay) / (bax * bax + bay * bay), 0.f, 1.f);
                    return std::hypot(pax - bax * t, pay - bay * t) - 1.9f;
                };
                float dCross = std::min(seg(17.5f, 17.5f, 30.5f, 30.5f), seg(30.5f, 17.5f, 17.5f, 30.5f));
                float cross = std::clamp(.5f - dCross, 0.f, 1.f);
                return disc * (1.f - cross * .82f) * .42f + cross * .88f;
            });
        }
    }

    bool ensureDevice(bool allowWarpFallback) {
        if (dev && ctx)
            return true;
        if (!wic)
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 3,
                                       D3D11_SDK_VERSION, &dev, nullptr, &ctx);
        if (FAILED(hr) && allowWarpFallback) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 3,
                                   D3D11_SDK_VERSION, &dev, nullptr, &ctx);
        }
        if (FAILED(hr))
            return false;

        if (FAILED(dev->CreateVertexShader(libFullVSBytes, sizeof libFullVSBytes, nullptr, &fullVS)) ||
            FAILED(dev->CreateVertexShader(libQuadVSBytes, sizeof libQuadVSBytes, nullptr, &quadVS)) ||
            FAILED(dev->CreatePixelShader(libKawaseDownPSBytes, sizeof libKawaseDownPSBytes, nullptr,
                                          &kawaseDownPS)) ||
            FAILED(dev->CreatePixelShader(libKawaseUpPSBytes, sizeof libKawaseUpPSBytes, nullptr,
                                          &kawaseUpPS)) ||
            FAILED(dev->CreatePixelShader(libBackdropPSBytes, sizeof libBackdropPSBytes, nullptr,
                                          &backdropPS)) ||
            FAILED(dev->CreatePixelShader(libCompositePSBytes, sizeof libCompositePSBytes, nullptr,
                                          &compositePS)) ||
            FAILED(dev->CreatePixelShader(libCardPSBytes, sizeof libCardPSBytes, nullptr, &cardPS)) ||
            FAILED(dev->CreatePixelShader(libGlassPSBytes, sizeof libGlassPSBytes, nullptr, &glassPS)) ||
            FAILED(dev->CreatePixelShader(libTexPSBytes, sizeof libTexPSBytes, nullptr, &texPS))) {
            destroyGpu();
            return false;
        }

        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(LibCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev->CreateBuffer(&cbd, nullptr, &cb))) {
            destroyGpu();
            return false;
        }

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(dev->CreateSamplerState(&sd, &sampler))) {
            destroyGpu();
            return false;
        }

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(dev->CreateBlendState(&bd, &blendPremul))) {
            destroyGpu();
            return false;
        }

        D3D11_BLEND_DESC bdRep{};
        bdRep.RenderTarget[0].BlendEnable = FALSE;
        bdRep.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(dev->CreateBlendState(&bdRep, &blendReplace))) {
            destroyGpu();
            return false;
        }

        initGlyphTextures();
        return true;
    }

    bool ensureTargets(int w, int h, bool withSwapChain) {
        if (!ensureDevice(true))
            return false;
        bool needResize = width != w || height != h || !blurHalf.tex || (withSwapChain && !swap);
        width = w;
        height = h;
        if (!needResize)
            return true;

        backRTV.Reset();
        if (withSwapChain) {
            if (!swap) {
                ComPtr<IDXGIDevice> dxgiDev;
                ComPtr<IDXGIAdapter> adapter;
                ComPtr<IDXGIFactory2> factory;
                if (FAILED(dev.As(&dxgiDev)) || FAILED(dxgiDev->GetAdapter(&adapter)) ||
                    FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
                    return false;
                DXGI_SWAP_CHAIN_DESC1 scd{};
                scd.Width = UINT(w);
                scd.Height = UINT(h);
                scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                scd.SampleDesc.Count = 1;
                scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                scd.BufferCount = 2;
                scd.Scaling = DXGI_SCALING_STRETCH;
                scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
                scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
                if (FAILED(factory->CreateSwapChainForComposition(dev.Get(), &scd, nullptr, &swap)))
                    return false;
                if (FAILED(DCompositionCreateDevice(dxgiDev.Get(), IID_PPV_ARGS(&comp))) ||
                    FAILED(comp->CreateTargetForHwnd(hwnd, TRUE, &dcompTarget)) ||
                    FAILED(comp->CreateVisual(&dcompVisual)) ||
                    FAILED(dcompVisual->SetContent(swap.Get())) ||
                    FAILED(dcompTarget->SetRoot(dcompVisual.Get())) || FAILED(comp->Commit()))
                    return false;
            } else {
                if (FAILED(swap->ResizeBuffers(2, UINT(w), UINT(h), DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
                    destroyGpu();
                    return ensureTargets(w, h, withSwapChain);
                }
            }
            ComPtr<ID3D11Texture2D> backBuf;
            if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&backBuf))) ||
                FAILED(dev->CreateRenderTargetView(backBuf.Get(), nullptr, &backRTV)))
                return false;
        }

        // Screen capture staging texture
        screenSRV.Reset();
        screenTex.Reset();
        D3D11_TEXTURE2D_DESC std{};
        std.Width = UINT(w);
        std.Height = UINT(h);
        std.MipLevels = 1;
        std.ArraySize = 1;
        std.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        std.SampleDesc.Count = 1;
        std.Usage = D3D11_USAGE_DEFAULT;
        std.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&std, nullptr, &screenTex)) ||
            FAILED(dev->CreateShaderResourceView(screenTex.Get(), nullptr, &screenSRV)))
            return false;

        int hw = std::max(1, w / 2), hh = std::max(1, h / 2);
        int qw = std::max(1, w / 4), qh = std::max(1, h / 4);
        int ew = std::max(1, w / 8), eh = std::max(1, h / 8);
        if (!createRT(blurHalf, hw, hh) || !createRT(blurQuarter, qw, qh) ||
            !createRT(blurEighth, ew, eh) || !createRT(sceneRT, w, h) || !createRT(sceneHalf, hw, hh) ||
            !createRT(sceneQuarter, qw, qh))
            return false;

        return true;
    }

    void updateCB(const LibCB& data) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx->Map(cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &data, sizeof data);
            ctx->Unmap(cb.Get(), 0);
        }
    }

    void setViewport(int w, int h) {
        D3D11_VIEWPORT vp{0.f, 0.f, float(w), float(h), 0.f, 1.f};
        ctx->RSSetViewports(1, &vp);
    }

    void runKawasePass(ID3D11ShaderResourceView* src, int srcW, int srcH, RT& dst, ID3D11PixelShader* ps,
                       float offset) {
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        ID3D11RenderTargetView* rtv = dst.rtv.Get();
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        setViewport(dst.w, dst.h);
        ctx->OMSetBlendState(blendReplace.Get(), nullptr, 0xFFFFFFFF);
        LibCB c{};
        c.rect[0] = 1.f / float(std::max(1, srcW));
        c.rect[1] = 1.f / float(std::max(1, srcH));
        c.rect[2] = offset;
        updateCB(c);
        ctx->VSSetShader(fullVS.Get(), nullptr, 0);
        ctx->PSSetShader(ps, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        ctx->PSSetShaderResources(0, 1, &src);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSrv);
    }

    void buildBlurredBackdrop() {
        if (!screenSRV || !blurHalf.rtv || !blurEighth.rtv)
            return;
        // Three-level Dual Kawase blur pyramid: 1 -> 1/2 -> 1/4 -> 1/8 -> 1/4 -> 1/2
        runKawasePass(screenSRV.Get(), width, height, blurHalf, kawaseDownPS.Get(), 1.5f);
        runKawasePass(blurHalf.srv.Get(), blurHalf.w, blurHalf.h, blurQuarter, kawaseDownPS.Get(), 2.2f);
        runKawasePass(blurQuarter.srv.Get(), blurQuarter.w, blurQuarter.h, blurEighth, kawaseDownPS.Get(),
                      2.8f);
        runKawasePass(blurEighth.srv.Get(), blurEighth.w, blurEighth.h, blurQuarter, kawaseUpPS.Get(), 2.4f);
        runKawasePass(blurQuarter.srv.Get(), blurQuarter.w, blurQuarter.h, blurHalf, kawaseUpPS.Get(), 2.0f);
    }

    bool captureDesktop(const RECT& rc) {
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0 || !screenTex)
            return false;
        HDC screenDC = GetDC(nullptr);
        HDC memDC = CreateCompatibleDC(screenDC);
        BITMAPINFO bi{{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
        BYTE* pixels = nullptr;
        HBITMAP dib = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
        bool ok = false;
        if (dib && pixels) {
            HGDIOBJ old = SelectObject(memDC, dib);
            if (BitBlt(memDC, 0, 0, w, h, screenDC, rc.left, rc.top, SRCCOPY)) {
                GdiFlush();
                // GDI BitBlt leaves alpha zeroed; force opaque alpha for shader sampling
                const size_t count = size_t(w) * size_t(h);
                for (size_t i = 0; i < count; ++i)
                    pixels[i * 4 + 3] = 255;
                ctx->UpdateSubresource(screenTex.Get(), 0, nullptr, pixels, UINT(w * 4), 0);
                ok = true;
            }
            SelectObject(memDC, old);
            DeleteObject(dib);
        }
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
        if (ok)
            buildBlurredBackdrop();
        return ok;
    }

    // Upload HICON -> D3D11 SRV, reusing applySolidSquareSquircle + <48px low-res detection
    IconTex* getIconTex(const AppEntry& app) {
        if (!app.icon || !app.icon->image || !dev || !wic)
            return nullptr;
        auto it = iconCache.find(app.pin.path);
        if (it != iconCache.end())
            return it->second.srv ? &it->second : nullptr;

        IconTex tex{};
        HICON hicon = app.icon->image;

        int nativeW = 0, nativeH = 0;
        ICONINFO ii{};
        if (GetIconInfo(hicon, &ii)) {
            BITMAP bm{};
            if (ii.hbmColor && GetObjectW(ii.hbmColor, sizeof bm, &bm)) {
                nativeW = bm.bmWidth;
                nativeH = std::abs(bm.bmHeight);
            } else if (ii.hbmMask && GetObjectW(ii.hbmMask, sizeof bm, &bm)) {
                nativeW = bm.bmWidth;
                nativeH = std::abs(bm.bmHeight) / 2;
            }
            if (ii.hbmColor)
                DeleteObject(ii.hbmColor);
            if (ii.hbmMask)
                DeleteObject(ii.hbmMask);
        }

        ComPtr<IWICBitmap> wicBmp;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateBitmapFromHICON(hicon, &wicBmp)) ||
            FAILED(wic->CreateFormatConverter(&conv)) ||
            FAILED(conv->Initialize(wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            iconCache.emplace(app.pin.path, tex);
            return nullptr;
        }

        UINT rawW = 0, rawH = 0;
        conv->GetSize(&rawW, &rawH);
        if (rawW == 0 || rawH == 0) {
            iconCache.emplace(app.pin.path, tex);
            return nullptr;
        }

        vector<BYTE> raw(size_t(rawW) * rawH * 4);
        if (FAILED(conv->CopyPixels(nullptr, rawW * 4, UINT(raw.size()), raw.data()))) {
            iconCache.emplace(app.pin.path, tex);
            return nullptr;
        }

        // Inspect tight non-transparent bounding box to detect both tiny <48px icons and jumbo padding
        int minX = int(rawW), minY = int(rawH), maxX = -1, maxY = -1;
        for (UINT y = 0; y < rawH; ++y) {
            for (UINT x = 0; x < rawW; ++x) {
                if (raw[(size_t(y) * rawW + x) * 4 + 3] > 16) {
                    minX = std::min(minX, int(x));
                    minY = std::min(minY, int(y));
                    maxX = std::max(maxX, int(x));
                    maxY = std::max(maxY, int(y));
                }
            }
        }
        int tightW = maxX >= minX ? maxX - minX + 1 : int(rawW);
        int tightH = maxY >= minY ? maxY - minY + 1 : int(rawH);
        int tightMax = std::max(tightW, tightH);
        int nativeMax = std::max(nativeW ? nativeW : int(rawW), nativeH ? nativeH : int(rawH));

        tex.lowRes = (nativeMax < 48) || (tightMax < 48);

        // Crop if low-res OR if Windows SHIL_JUMBO left a smaller icon tucked in top-left corner
        bool topLeftJumbo = (rawW >= 96 && tightMax < int(rawW * 0.72f) && maxX < int(rawW * 0.75f) &&
                             maxY < int(rawH * 0.75f));
        vector<BYTE> finalPixels;
        UINT finalW = rawW, finalH = rawH;

        if (tex.lowRes || topLeftJumbo) {
            int pad = tex.lowRes ? 2 : std::max(2, tightMax / 24);
            int side = std::min(int(std::max(rawW, rawH)), tightMax + pad * 2);
            side = std::max(side, 16);
            int cx = (minX + maxX) / 2;
            int cy = (minY + maxY) / 2;
            int sx0 = cx - side / 2;
            int sy0 = cy - side / 2;
            finalW = UINT(side);
            finalH = UINT(side);
            finalPixels.assign(size_t(finalW) * finalH * 4, 0);
            for (int y = 0; y < side; ++y) {
                int sy = sy0 + y;
                if (sy < 0 || sy >= int(rawH))
                    continue;
                for (int x = 0; x < side; ++x) {
                    int sx = sx0 + x;
                    if (sx < 0 || sx >= int(rawW))
                        continue;
                    const BYTE* src = &raw[(size_t(sy) * rawW + sx) * 4];
                    BYTE* dst = &finalPixels[(size_t(y) * side + x) * 4];
                    dst[0] = src[0];
                    dst[1] = src[1];
                    dst[2] = src[2];
                    dst[3] = src[3];
                }
            }
        } else {
            finalPixels = std::move(raw);
        }

        // Reuse Glass's applySolidSquareSquircle for normal-resolution 1:1 solid square icons
        if (!tex.lowRes && squircleIcons) {
            applySolidSquareSquircle(finalPixels.data(), finalW, finalH);
        }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = finalW;
        td.Height = finalH;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        bool mipmap = !tex.lowRes && finalW >= 64 && finalH >= 64;
        td.MipLevels = mipmap ? 0 : 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mipmap ? D3D11_BIND_RENDER_TARGET : 0);
        td.MiscFlags = mipmap ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;

        ComPtr<ID3D11Texture2D> d3dTex;
        D3D11_SUBRESOURCE_DATA initData{finalPixels.data(), finalW * 4, 0};
        if (SUCCEEDED(dev->CreateTexture2D(&td, mipmap ? nullptr : &initData, &d3dTex))) {
            if (mipmap)
                ctx->UpdateSubresource(d3dTex.Get(), 0, nullptr, finalPixels.data(), finalW * 4, 0);
            if (SUCCEEDED(dev->CreateShaderResourceView(d3dTex.Get(), nullptr, &tex.srv))) {
                if (mipmap)
                    ctx->GenerateMips(tex.srv.Get());
                tex.w = int(finalW);
                tex.h = int(finalH);
            }
        }

        auto [insIt, _] = iconCache.emplace(app.pin.path, std::move(tex));
        return insIt->second.srv ? &insIt->second : nullptr;
    }

    // Crisp cached white-alpha text textures via GDI -> D3D11 SRV
    const TextTex* getTextTex(const wstring& text, float fontDip, int weight, int maxWidthPx, UINT flags) {
        if (text.empty() || !dev)
            return nullptr;
        if (std::fabs(textCacheDpi - dpi) > 0.01f) {
            textCache.clear();
            textCacheDpi = dpi;
        }
        if (textCache.size() > 640)
            textCache.clear();

        int fontPx = std::max(10, int(std::round(fontDip * dpi)));
        TextKey key{text, fontPx, weight, std::max(16, maxWidthPx), flags};
        if (auto it = textCache.find(key); it != textCache.end())
            return &it->second;

        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = CreateFontW(-fontPx, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 ANTIALIASED_QUALITY, 0, i18n::fontFace());
        HGDIOBJ prevFont = SelectObject(dc, font);

        RECT measure{0, 0, key.maxWidth, 0};
        DrawTextW(dc, text.c_str(), int(text.size()), &measure, flags | DT_CALCRECT);
        int texW = std::clamp(int(measure.right - measure.left) + 6, 4, key.maxWidth + 4);
        int texH = std::clamp(int(measure.bottom - measure.top) + 4, fontPx + 4, fontPx * 3 + 8);
        SIZE exact{};
        GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &exact);

        BITMAPINFO bi{{sizeof(BITMAPINFOHEADER), texW, -texH, 1, 32, BI_RGB}};
        RGBQUAD* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
        TextTex out{};
        if (bmp && bits) {
            HGDIOBJ oldBmp = SelectObject(dc, bmp);
            std::memset(bits, 0, size_t(texW) * texH * 4);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            RECT drawRc{2, 2, texW - 2, texH - 2};
            DrawTextW(dc, text.c_str(), int(text.size()), &drawRc, flags);
            GdiFlush();
            const size_t count = size_t(texW) * size_t(texH);
            for (size_t i = 0; i < count; ++i) {
                BYTE a = bits[i].rgbRed;
                bits[i] = {a, a, a, a};
            }
            SelectObject(dc, oldBmp);
            D3D11_TEXTURE2D_DESC td{};
            td.Width = UINT(texW);
            td.Height = UINT(texH);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA sd{bits, UINT(texW * 4), 0};
            ComPtr<ID3D11Texture2D> d3dTex;
            if (SUCCEEDED(dev->CreateTexture2D(&td, &sd, &d3dTex)) &&
                SUCCEEDED(dev->CreateShaderResourceView(d3dTex.Get(), nullptr, &out.srv))) {
                out.w = texW;
                out.h = texH;
                out.textWidth = exact.cx;
            }
            DeleteObject(bmp);
        }
        SelectObject(dc, prevFont);
        DeleteObject(font);
        DeleteDC(dc);

        auto [it, _] = textCache.emplace(std::move(key), std::move(out));
        return it->second.srv ? &it->second : nullptr;
    }

    int measurePrefixPx(const wstring& text, size_t count, float fontDip, int weight) const {
        if (count == 0 || text.empty())
            return 0;
        count = std::min(count, text.size());
        HDC dc = CreateCompatibleDC(nullptr);
        int fontPx = std::max(10, int(std::round(fontDip * dpi)));
        HFONT font = CreateFontW(-fontPx, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 ANTIALIASED_QUALITY, 0, i18n::fontFace());
        HGDIOBJ prev = SelectObject(dc, font);
        SIZE sz{};
        GetTextExtentPoint32W(dc, text.c_str(), int(count), &sz);
        SelectObject(dc, prev);
        DeleteObject(font);
        DeleteDC(dc);
        return sz.cx;
    }

    // ========================================================================
    // Catalog Grouping & Async Enumeration
    // ========================================================================

    void refreshCustomCategories() {
        if (!library_categories::fileChanged(customFileMtime, hasCustomFile))
            return;
        fs::file_time_type mtime{};
        hasCustomFile = library_categories::loadFromFile(customOverrides, &mtime);
        customFileMtime = hasCustomFile ? mtime : fs::file_time_type{};
    }

    void rebuildGroups() {
        groups.clear();
        appByPath.clear();
        appHidden.assign(apps.size(), false);
        for (int i = 0; i < int(apps.size()); ++i) {
            appByPath[apps[i].pin.path] = i;
            if (callbacks.isPinned)
                apps[i].pinned = callbacks.isPinned(apps[i].pin);
        }

        auto sortGroup = [&](vector<int>& indices) {
            std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
                if (apps[a].pinned != apps[b].pinned)
                    return apps[a].pinned > apps[b].pinned;
                return lstrcmpiW(apps[a].displayName.c_str(), apps[b].displayName.c_str()) < 0;
            });
        };

        if (!customOverrides.empty()) {
            std::unordered_map<wstring, size_t> groupIdxByLower;
            vector<CategoryGroup> ordered;
            ordered.reserve(customOverrides.groups.size() + int(Category::Count));
            for (const auto& [title, _] : customOverrides.groups) {
                wstring lowerTitle = library_categories::toLowerTrim(title);
                if (groupIdxByLower.emplace(lowerTitle, ordered.size()).second)
                    ordered.push_back({title, {}});
            }

            vector<vector<int>> fallbackBuckets(static_cast<size_t>(Category::Count));
            for (int i = 0; i < int(apps.size()); ++i) {
                wstring key = library_categories::toLowerTrim(apps[i].displayName);
                if (customOverrides.hiddenApps.contains(key)) {
                    appHidden[i] = true;
                    continue;
                }
                if (auto it = customOverrides.appToGroup.find(key); it != customOverrides.appToGroup.end()) {
                    wstring lowerGroup = library_categories::toLowerTrim(it->second);
                    if (auto git = groupIdxByLower.find(lowerGroup); git != groupIdxByLower.end()) {
                        ordered[git->second].appIndices.push_back(i);
                        continue;
                    }
                }
                wstring fbTitle(i18n::tr(categoryKey(apps[i].category)));
                wstring fbLower = library_categories::toLowerTrim(fbTitle);
                if (auto git = groupIdxByLower.find(fbLower); git != groupIdxByLower.end()) {
                    ordered[git->second].appIndices.push_back(i);
                } else {
                    int c = std::clamp(int(apps[i].category), 0, int(Category::Count) - 1);
                    fallbackBuckets[c].push_back(i);
                }
            }

            for (auto& grp : ordered) {
                if (!grp.appIndices.empty()) {
                    sortGroup(grp.appIndices);
                    groups.push_back(std::move(grp));
                }
            }
            for (int c = 0; c < int(Category::Count); ++c) {
                if (!fallbackBuckets[c].empty()) {
                    sortGroup(fallbackBuckets[c]);
                    groups.push_back({wstring(i18n::tr(categoryKey(Category(c)))), std::move(fallbackBuckets[c])});
                }
            }
        } else {
            for (int c = 0; c < int(Category::Count); ++c) {
                CategoryGroup grp;
                grp.title = i18n::tr(categoryKey(Category(c)));
                for (int i = 0; i < int(apps.size()); ++i) {
                    if (int(apps[i].category) == c)
                        grp.appIndices.push_back(i);
                }
                if (!grp.appIndices.empty()) {
                    sortGroup(grp.appIndices);
                    groups.push_back(std::move(grp));
                }
            }
        }

        if (expandedGroup >= int(groups.size())) {
            expandedGroup = -1;
            modalSpring = {};
        }
        bool settled = !animate || (!dismissing && openSpring.value >= 0.99f && seconds() - openedAt > 0.35);
        Motion initMotion = settled ? Motion{1.f, 0.f} : Motion{0.f, 0.f};
        if (cardSprings.size() != groups.size())
            cardSprings.resize(groups.size(), initMotion);
        updateSearch();
        computeMetrics();
        markDirty();
    }

    void updateSearch() {
        searchHits.clear();
        wstring fullQuery = query + imeComp;
        if (fullQuery.empty()) {
            searchScrollGoal = 0.f;
            searchSelected = 0;
            return;
        }
        for (int i = 0; i < int(apps.size()); ++i) {
            if (i < int(appHidden.size()) && appHidden[i])
                continue;
            int sc = fuzzyScore(fullQuery, apps[i].displayName, apps[i].searchTokens);
            if (sc > 0)
                searchHits.push_back({i, sc + (apps[i].pinned ? 20 : 0)});
        }
        std::stable_sort(searchHits.begin(), searchHits.end(), [&](const SearchHit& a, const SearchHit& b) {
            if (a.score != b.score)
                return a.score > b.score;
            return lstrcmpiW(apps[a.appIndex].displayName.c_str(), apps[b.appIndex].displayName.c_str()) < 0;
        });
        searchSelected = searchHits.empty() ? -1 : 0;
        searchScrollGoal = 0.f;
    }

    void startAsyncEnumeration() {
        cancelWorker();
        loading = !catalogLoaded;
        auto shared = std::make_shared<WorkerShared>();
        worker = shared;
        HWND targetHwnd = hwnd;

        // Snapshot already-loaded icons so we don't re-extract them unnecessarily
        std::unordered_map<wstring, integration::Icon> existingIcons;
        for (const auto& a : apps)
            if (a.icon && a.icon->image)
                existingIcons.emplace(a.pin.path, a.icon);

        std::thread([shared, targetHwnd, existingIcons = std::move(existingIcons)]() mutable {
            HRESULT com = OleInitialize(nullptr);
            std::unordered_map<wstring, wstring> folderByStem, folderByTarget;
            collectStartMenuFolders(folderByStem, folderByTarget);

            if (shared->cancelled.load()) {
                if (SUCCEEDED(com))
                    OleUninitialize();
                return;
            }

            integration::IconBatch batch;
            auto appPins = batch.applications(false);
            auto targetPins = batch.applications(true);
            std::unordered_map<wstring, wstring> targetByPath;
            targetByPath.reserve(targetPins.size());
            for (auto& tp : targetPins)
                targetByPath.emplace(std::move(tp.path), std::move(tp.name));

            auto steamPins = integration::steamApps();
            std::set<wstring> steamNames;
            for (const auto& sp : steamPins)
                steamNames.insert(toLowerCopy(sp.name));

            vector<AppEntry> result;
            std::set<integration::PinKey> seenKeys;
            std::set<wstring> seenNames;

            auto addApp = [&](Pin pin, const wstring& targetPath, bool isSteam) {
                if (pin.path.empty())
                    return;
                wstring name = pin.name;
                if (auto pos = name.find(L'\n'); pos != wstring::npos)
                    name.resize(pos);
                if (name.empty())
                    name = integration::title(pin);
                if (isNoiseApp(name, pin.path, targetPath))
                    return;

                auto key = integration::pinKey(pin);
                if (!seenKeys.insert(key).second)
                    return;
                auto lowerName = toLowerCopy(name);
                if (!seenNames.insert(lowerName).second)
                    return;

                wstring folder;
                if (!targetPath.empty()) {
                    auto tl = toLowerCopy(targetPath);
                    if (auto it = folderByTarget.find(tl); it != folderByTarget.end())
                        folder = it->second;
                    else if (auto it2 = folderByTarget.find(toLowerCopy(fs::path(targetPath).filename().wstring()));
                             it2 != folderByTarget.end())
                        folder = it2->second;
                }
                if (folder.empty()) {
                    if (auto it = folderByStem.find(lowerName); it != folderByStem.end())
                        folder = it->second;
                }

                bool steamFlag = isSteam || steamNames.contains(lowerName);
                AppEntry entry;
                entry.pin = std::move(pin);
                entry.displayName = std::move(name);
                entry.targetPath = targetPath;
                entry.startMenuFolder = std::move(folder);
                entry.isSteam = steamFlag;
                entry.category =
                    classifyApp(entry.displayName, entry.pin.path, entry.targetPath, entry.startMenuFolder,
                                entry.isSteam);
                entry.searchTokens = buildSearchTokens(entry.displayName, entry.pin.path, entry.targetPath);
                if (auto it = existingIcons.find(entry.pin.path); it != existingIcons.end())
                    entry.icon = it->second;
                result.push_back(std::move(entry));
            };

            // Add Steam apps first so their rich steam:// pins take priority over duplicate Start Menu shortcuts
            for (auto& sp : steamPins)
                addApp(sp, sp.directory, true);

            for (auto& ap : appPins) {
                wstring target;
                if (auto it = targetByPath.find(ap.path); it != targetByPath.end())
                    target = it->second;
                addApp(std::move(ap), target, false);
            }

            if (shared->cancelled.load()) {
                if (SUCCEEDED(com))
                    OleUninitialize();
                return;
            }

            // Build prioritized icon extraction order: first 7 apps in each category first, then rest
            vector<size_t> order;
            order.reserve(result.size());
            vector<bool> queued(result.size(), false);
            for (int c = 0; c < int(Category::Count); ++c) {
                int picked = 0;
                for (size_t i = 0; i < result.size() && picked < 7; ++i) {
                    if (int(result[i].category) == c && !queued[i]) {
                        queued[i] = true;
                        order.push_back(i);
                        ++picked;
                    }
                }
            }
            for (size_t i = 0; i < result.size(); ++i)
                if (!queued[i])
                    order.push_back(i);

            vector<Pin> pinsToResolve;
            pinsToResolve.reserve(order.size());
            for (size_t idx : order)
                if (!result[idx].icon)
                    pinsToResolve.push_back(result[idx].pin);

            auto notify = [&](UINT msg) {
                if (targetHwnd && !shared->cancelled.load() && IsWindow(targetHwnd))
                    PostMessageW(targetHwnd, msg, 0, 0);
            };

            {
                std::lock_guard lk(shared->lock);
                shared->discovered = std::move(result);
                shared->catalogComplete = true;
            }
            notify(MSG_CATALOG_READY);

            // Progressive background icon loading in small batches
            size_t batchCount = 0;
            for (const auto& pin : pinsToResolve) {
                if (shared->cancelled.load())
                    break;
                integration::Icon icon;
                if (pin.path.starts_with(::apps))
                    icon = batch.resolve(pin);
                if (!icon)
                    icon = integration::load(pin);
                if (icon && icon->image) {
                    std::lock_guard lk(shared->lock);
                    shared->iconQueue.emplace_back(pin.path, std::move(icon));
                }
                if (++batchCount % 6 == 0)
                    notify(MSG_ICONS_READY);
            }
            notify(MSG_ICONS_READY);

            if (SUCCEEDED(com))
                OleUninitialize();
        }).detach();
    }

    void drainWorkerMessages() {
        if (!worker)
            return;
        bool needRebuild = false;
        std::deque<std::pair<wstring, integration::Icon>> readyIcons;
        {
            std::lock_guard lk(worker->lock);
            if (worker->catalogComplete && !worker->discovered.empty()) {
                apps = std::move(worker->discovered);
                worker->discovered.clear();
                catalogLoaded = true;
                loading = false;
                catalogTimestamp = seconds();
                needRebuild = true;
            }
            if (!worker->iconQueue.empty())
                readyIcons.swap(worker->iconQueue);
        }
        if (needRebuild) {
            refreshCustomCategories();
            rebuildGroups();
        }
        if (!readyIcons.empty()) {
            for (auto& [path, icon] : readyIcons) {
                if (auto it = appByPath.find(path); it != appByPath.end())
                    apps[it->second].icon = std::move(icon);
            }
            markDirty();
        }
    }

    // ========================================================================
    // Layout Metrics & Hit Testing (shared identically by render + input)
    // ========================================================================

    void computeMetrics() {
        float lw = width / dpi;
        float lh = height / dpi;

        // Top centered floating pill search box
        float searchW = std::clamp(lw * 0.27f, 320.f, 430.f);
        float searchH = 44.f;
        float searchY = std::clamp(lh * 0.055f, 32.f, 64.f);
        m.searchBox = {px((lw - searchW) * .5f), px(searchY), px(searchW), px(searchH)};
        float clrSize = px(28.f);
        m.clearBtn = {m.searchBox.right() - clrSize - px(8.f), m.searchBox.cy() - clrSize * .5f, clrSize,
                      clrSize};

        m.gridTop = m.searchBox.bottom() + px(34.f);
        m.gridBottom = float(height) - px(42.f);

        // Adaptive 3-4 column squircle category cards
        int groupCount = std::max(1, int(groups.size()));
        int maxCols = lw >= 1160.f ? 4 : (lw >= 760.f ? 3 : 2);
        m.cols = std::min(maxCols, groupCount);
        if (m.cols < 1)
            m.cols = 1;

        float availW = lw * (lw >= 1600.f ? 0.64f : 0.78f);
        float availH = std::max(260.f, (m.gridBottom - m.gridTop) / dpi);
        float colGapDip = lw >= 1400.f ? 38.f : 28.f;
        float rowGapDip = 32.f;
        float titleGapDip = 10.f;
        float titleHDip = 26.f;

        float maxCardW = (availW - (m.cols - 1) * colGapDip) / float(m.cols);
        int rows = (groupCount + m.cols - 1) / m.cols;
        int visibleRows = std::min(rows, 2);
        float maxCardH = (availH - visibleRows * (titleGapDip + titleHDip) - (visibleRows - 1) * rowGapDip) /
                         float(visibleRows);
        float cardDip = std::clamp(std::min(maxCardW, maxCardH), 166.f, 240.f);

        m.cardSize = px(cardDip);
        m.colGap = px(colGapDip);
        m.rowGap = px(rowGapDip);
        m.titleGap = px(titleGapDip);
        m.titleH = px(titleHDip);

        float totalGridW = m.cols * m.cardSize + (m.cols - 1) * m.colGap;
        m.gridLeft = (float(width) - totalGridW) * .5f;
        m.mainContentH = rows * (m.cardSize + m.titleGap + m.titleH) + std::max(0, rows - 1) * m.rowGap;
        float viewH = m.gridBottom - m.gridTop;
        m.mainContentH = std::max(m.mainContentH, 0.f);
        mainScrollMax = std::max(0.f, m.mainContentH - viewH);
        mainScrollGoal = std::clamp(mainScrollGoal, 0.f, mainScrollMax);

        // Zoomed category glass modal panel (centered)
        float modalW = std::clamp(lw * 0.56f, 520.f, 840.f);
        float modalH = std::clamp(lh * 0.64f, 380.f, 660.f);
        float modalY = (lh - modalH) * .5f + 22.f;
        m.modalPanel = {px((lw - modalW) * .5f), px(modalY), px(modalW), px(modalH)};
        m.modalHeaderY = m.modalPanel.y - px(52.f);
        m.modalCols = modalW >= 700.f ? 5 : 4;
        m.modalPadX = px(32.f);
        m.modalPadY = px(28.f);
        m.modalCellW = (m.modalPanel.w - 2.f * m.modalPadX) / float(m.modalCols);
        m.modalIconSize = px(std::clamp(modalW >= 700.f ? 68.f : 64.f, 56.f, 72.f));
        m.modalCellH = m.modalIconSize + px(42.f);

        if (expandedGroup >= 0 && expandedGroup < int(groups.size())) {
            int n = int(groups[expandedGroup].appIndices.size());
            int mRows = (n + m.modalCols - 1) / m.modalCols;
            float contentH = m.modalPadY * 2.f + mRows * m.modalCellH;
            modalScrollMax = std::max(0.f, contentH - m.modalPanel.h);
            modalScrollGoal = std::clamp(modalScrollGoal, 0.f, modalScrollMax);
        } else {
            modalScrollMax = 0.f;
            modalScrollGoal = 0.f;
        }

        // Flat search app grid
        float searchGridW = std::clamp(lw * 0.66f, 540.f, 1080.f);
        m.searchCols = lw >= 1280.f ? 6 : (lw >= 880.f ? 5 : 4);
        m.searchLeft = (float(width) - px(searchGridW)) * .5f;
        m.searchCellW = px(searchGridW) / float(m.searchCols);
        m.searchIconSize = px(68.f);
        m.searchCellH = m.searchIconSize + px(46.f);
        int sRows = (int(searchHits.size()) + m.searchCols - 1) / m.searchCols;
        float sContentH = sRows * m.searchCellH + px(24.f);
        searchScrollMax = std::max(0.f, sContentH - viewH);
        searchScrollGoal = std::clamp(searchScrollGoal, 0.f, searchScrollMax);
    }

    float mainGridStartY() const {
        float viewH = m.gridBottom - m.gridTop;
        if (m.mainContentH < viewH)
            return m.gridTop + (viewH - m.mainContentH) * .42f;
        return m.gridTop - mainScrollSpring.value;
    }

    RectF mainCardRect(int groupIdx) const {
        int col = groupIdx % m.cols;
        int row = groupIdx / m.cols;
        float x = m.gridLeft + col * (m.cardSize + m.colGap);
        float y = mainGridStartY() + row * (m.cardSize + m.titleGap + m.titleH + m.rowGap);
        return {x, y, m.cardSize, m.cardSize};
    }

    RectF cardQuadrantRect(const RectF& card, int q) const {
        float pad = card.w * 0.095f;
        float gap = card.w * 0.075f;
        float cell = (card.w - 2.f * pad - gap) * .5f;
        int qx = q & 1;
        int qy = (q >> 1) & 1;
        return {card.x + pad + qx * (cell + gap), card.y + pad + qy * (cell + gap), cell, cell};
    }

    RectF cardMiniSlotRect(const RectF& miniArea, int sub) const {
        float gap = miniArea.w * 0.11f;
        float cell = (miniArea.w - gap) * .5f;
        int sx = sub & 1;
        int sy = (sub >> 1) & 1;
        return {miniArea.x + sx * (cell + gap), miniArea.y + sy * (cell + gap), cell, cell};
    }

    RectF modalAppIconRect(const RectF& panel, int idx) const {
        int col = idx % m.modalCols;
        int row = idx / m.modalCols;
        float cellX = panel.x + m.modalPadX + col * m.modalCellW;
        float cellY = panel.y + m.modalPadY + row * m.modalCellH - modalScrollSpring.value;
        return {cellX + (m.modalCellW - m.modalIconSize) * .5f, cellY + px(4.f), m.modalIconSize,
                m.modalIconSize};
    }

    RectF modalAppCellRect(const RectF& panel, int idx) const {
        int col = idx % m.modalCols;
        int row = idx / m.modalCols;
        float cellX = panel.x + m.modalPadX + col * m.modalCellW;
        float cellY = panel.y + m.modalPadY + row * m.modalCellH - modalScrollSpring.value;
        return {cellX + px(4.f), cellY, m.modalCellW - px(8.f), m.modalCellH - px(4.f)};
    }

    RectF searchAppIconRect(int idx) const {
        int col = idx % m.searchCols;
        int row = idx / m.searchCols;
        float cellX = m.searchLeft + col * m.searchCellW;
        float cellY = m.gridTop + px(8.f) + row * m.searchCellH - searchScrollSpring.value;
        return {cellX + (m.searchCellW - m.searchIconSize) * .5f, cellY + px(4.f), m.searchIconSize,
                m.searchIconSize};
    }

    RectF searchAppCellRect(int idx) const {
        int col = idx % m.searchCols;
        int row = idx / m.searchCols;
        float cellX = m.searchLeft + col * m.searchCellW;
        float cellY = m.gridTop + px(8.f) + row * m.searchCellH - searchScrollSpring.value;
        return {cellX + px(6.f), cellY, m.searchCellW - px(12.f), m.searchCellH - px(4.f)};
    }

    HitResult hitTest(POINT pt) const {
        HitResult r{};
        float x = float(pt.x), y = float(pt.y);

        // Search pill is always interactive unless modal is expanded
        if (expandedGroup < 0 && m.searchBox.contains(x, y)) {
            r.onSearchBox = true;
            if ((!query.empty() || !imeComp.empty()) && m.clearBtn.contains(x, y)) {
                r.kind = HoverKind::ClearBtn;
                r.primary = 0;
            }
            return r;
        }

        // Expanded category modal takes priority when open
        if (expandedGroup >= 0 && expandedGroup < int(groups.size())) {
            if (m.modalPanel.contains(x, y)) {
                r.onModalPanel = true;
                const auto& grp = groups[expandedGroup];
                for (int i = 0; i < int(grp.appIndices.size()); ++i) {
                    auto cell = modalAppCellRect(m.modalPanel, i);
                    if (cell.bottom() < m.modalPanel.y || cell.y > m.modalPanel.bottom())
                        continue;
                    if (cell.contains(x, y)) {
                        r.kind = HoverKind::ModalApp;
                        r.primary = i;
                        return r;
                    }
                }
            }
            return r;
        }

        // Flat search grid mode
        if (!query.empty() || !imeComp.empty()) {
            if (y >= m.gridTop && y <= m.gridBottom) {
                for (int i = 0; i < int(searchHits.size()); ++i) {
                    auto cell = searchAppCellRect(i);
                    if (cell.bottom() < m.gridTop || cell.y > m.gridBottom)
                        continue;
                    if (cell.contains(x, y)) {
                        r.kind = HoverKind::SearchApp;
                        r.primary = i;
                        return r;
                    }
                }
            }
            return r;
        }

        // Main category cards grid
        if (y >= m.gridTop - px(10.f) && y <= m.gridBottom + px(10.f)) {
            for (int g = 0; g < int(groups.size()); ++g) {
                auto card = mainCardRect(g);
                if (card.bottom() < m.gridTop - px(16.f) || card.y > m.gridBottom + px(16.f))
                    continue;
                if (card.contains(x, y)) {
                    r.onCardBody = true;
                    r.cardCategory = g;
                    const auto& grp = groups[g];
                    int bigCount = std::min(3, int(grp.appIndices.size()));
                    for (int s = 0; s < bigCount; ++s) {
                        if (cardQuadrantRect(card, s).contains(x, y)) {
                            r.kind = HoverKind::MainIcon;
                            r.primary = g;
                            r.secondary = s;
                            return r;
                        }
                    }
                    // Bottom-right 2x2 mini-grid or any empty space inside the card expands category
                    r.kind = HoverKind::MainMini;
                    r.primary = g;
                    return r;
                }
            }
        }
        return r;
    }

    static uint64_t hoverKey(HoverKind k, int a, int b = 0) {
        return (uint64_t(k) << 40) | (uint64_t(uint32_t(a)) << 16) | uint64_t(uint16_t(b));
    }

    float hoverValue(HoverKind k, int a, int b = 0) const {
        auto it = hoverSprings.find(hoverKey(k, a, b));
        return it == hoverSprings.end() ? 0.f : it->second.value;
    }

    // ========================================================================
    // GPU Drawing Helpers
    // ========================================================================

    void drawCard(const RectF& rc, float cornerR, float superN, const float fill[4], const float border[4],
                  float opacity, float shadowA = 0.f, float shadowPad = 0.f, float sheen = 0.f,
                  float bgMix = 0.f, float borderW = 1.f, const RectF* clip = nullptr) {
        if (opacity <= 0.001f || rc.w <= 0.5f || rc.h <= 0.5f)
            return;
        LibCB c{};
        c.rect[0] = rc.x;
        c.rect[1] = rc.y;
        c.rect[2] = rc.w;
        c.rect[3] = rc.h;
        c.viewport[0] = float(width);
        c.viewport[1] = float(height);
        c.viewport[2] = dark ? 1.f : 0.f;
        c.viewport[3] = opacity;
        for (int i = 0; i < 4; ++i) {
            c.fillColor[i] = fill[i];
            c.borderColor[i] = border[i];
        }
        c.shape[0] = cornerR;
        c.shape[1] = superN;
        c.shape[2] = shadowA;
        c.shape[3] = shadowPad;
        if (clip) {
            c.clipRect[0] = clip->x;
            c.clipRect[1] = clip->y;
            c.clipRect[2] = clip->right();
            c.clipRect[3] = clip->bottom();
        }
        c.extra[0] = sheen;
        c.extra[1] = bgMix;
        c.extra[3] = borderW;
        updateCB(c);

        ctx->VSSetShader(quadVS.Get(), nullptr, 0);
        ctx->PSSetShader(cardPS.Get(), nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        ID3D11ShaderResourceView* bgSrv = bgMix > 0.001f ? blurHalf.srv.Get() : nullptr;
        ctx->PSSetShaderResources(0, 1, &bgSrv);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->Draw(4, 0);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
    }

    void drawGlass(const RectF& rc, float cornerR, float superN, const float baseCol[4], float opacity,
                   float shadowA, float shadowPad, float thickness, float frost, float tint,
                   float rimBoost = 1.f, ID3D11ShaderResourceView* bgSrv = nullptr,
                   const RectF* clip = nullptr) {
        if (opacity <= 0.001f || rc.w <= 0.5f || rc.h <= 0.5f || !glassPS)
            return;
        LibCB c{};
        c.rect[0] = rc.x;
        c.rect[1] = rc.y;
        c.rect[2] = rc.w;
        c.rect[3] = rc.h;
        c.viewport[0] = float(width);
        c.viewport[1] = float(height);
        c.viewport[2] = dark ? 1.f : 0.f;
        c.viewport[3] = opacity;
        for (int i = 0; i < 4; ++i)
            c.fillColor[i] = baseCol[i];
        c.shape[0] = cornerR;
        c.shape[1] = superN;
        c.shape[2] = shadowA;
        c.shape[3] = shadowPad;
        if (clip) {
            c.clipRect[0] = clip->x;
            c.clipRect[1] = clip->y;
            c.clipRect[2] = clip->right();
            c.clipRect[3] = clip->bottom();
        }
        c.glassParams[0] = thickness;
        c.glassParams[1] = frost;
        c.glassParams[2] = tint;
        c.glassParams[3] = dpi;
        c.pointerParams[0] = mousePt.x > 0 ? float(mousePt.x) : 0.f;
        c.pointerParams[1] = mousePt.y > 0 ? float(mousePt.y) : 0.f;
        c.pointerParams[3] = rimBoost;
        updateCB(c);

        ctx->VSSetShader(quadVS.Get(), nullptr, 0);
        ctx->PSSetShader(glassPS.Get(), nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        ID3D11ShaderResourceView* src = bgSrv ? bgSrv : blurHalf.srv.Get();
        ctx->PSSetShaderResources(0, 1, &src);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->Draw(4, 0);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
    }

    void drawTexture(ID3D11ShaderResourceView* srv, const RectF& rc, const float tint[4], float opacity,
                     const RectF* clip = nullptr) {
        if (!srv || opacity <= 0.001f || rc.w <= 0.5f || rc.h <= 0.5f)
            return;
        LibCB c{};
        c.rect[0] = rc.x;
        c.rect[1] = rc.y;
        c.rect[2] = rc.w;
        c.rect[3] = rc.h;
        c.viewport[0] = float(width);
        c.viewport[1] = float(height);
        c.viewport[2] = dark ? 1.f : 0.f;
        c.viewport[3] = opacity;
        for (int i = 0; i < 4; ++i)
            c.fillColor[i] = tint[i];
        if (clip) {
            c.clipRect[0] = clip->x;
            c.clipRect[1] = clip->y;
            c.clipRect[2] = clip->right();
            c.clipRect[3] = clip->bottom();
        }
        updateCB(c);

        ctx->VSSetShader(quadVS.Get(), nullptr, 0);
        ctx->PSSetShader(texPS.Get(), nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        ctx->PSSetShaderResources(0, 1, &srv);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->Draw(4, 0);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
    }

    void drawLabel(const wstring& text, float x, float y, float maxW, float fontDip, int weight,
                   const float color[4], float opacity, UINT flags = DT_SINGLELINE | DT_END_ELLIPSIS | DT_CENTER | DT_NOPREFIX,
                   const RectF* clip = nullptr, bool shadow = true) {
        auto* tex = getTextTex(text, fontDip, weight, int(std::ceil(maxW)), flags);
        if (!tex)
            return;
        float drawX = x;
        if (flags & DT_CENTER)
            drawX = x + (maxW - float(tex->w)) * .5f;
        RectF rc{std::round(drawX), std::round(y), float(tex->w), float(tex->h)};
        if (shadow && dark) {
            float sh[4]{0.f, 0.f, 0.f, color[3] * 0.42f};
            RectF shRc{rc.x, rc.y + px(1.f), rc.w, rc.h};
            drawTexture(tex->srv.Get(), shRc, sh, opacity, clip);
        }
        drawTexture(tex->srv.Get(), rc, color, opacity, clip);
    }

    void drawAppIcon(int appIndex, const RectF& slotRc, float opacity, float scale = 1.f,
                     const RectF* clip = nullptr) {
        if (appIndex < 0 || appIndex >= int(apps.size()) || opacity <= 0.001f)
            return;
        RectF rc = slotRc;
        if (std::fabs(scale - 1.f) > 0.001f) {
            float nw = rc.w * scale, nh = rc.h * scale;
            rc = {rc.cx() - nw * .5f, rc.cy() - nh * .5f, nw, nh};
        }
        const auto& app = apps[appIndex];
        auto* tex = getIconTex(app);
        if (!tex || !tex->srv) {
            // Soft placeholder squircle while background icon batch resolves
            float fill[4] = {dark ? 0.30f : 0.78f, dark ? 0.34f : 0.82f, dark ? 0.42f : 0.88f,
                             dark ? 0.32f : 0.48f};
            float rim[4] = {1.f, 1.f, 1.f, dark ? 0.14f : 0.42f};
            drawCard(rc, rc.w * 0.2237f, 3.25f, fill, rim, opacity, 0.f, 0.f, 0.04f, 0.f, 1.f, clip);
            return;
        }
        static constexpr float kWhite[4]{1.f, 1.f, 1.f, 1.f};
        if (tex->lowRes) {
            // Place < 48px low-res icons onto a soft translucent squircle tray to avoid blurry stretching
            float trayFill[4] = {dark ? 0.94f : 1.0f, dark ? 0.96f : 1.0f, dark ? 1.0f : 1.0f,
                                 dark ? 0.16f : 0.78f};
            float trayRim[4] = {1.f, 1.f, 1.f, dark ? 0.22f : 0.72f};
            drawCard(rc, rc.w * 0.2237f, 3.25f, trayFill, trayRim, opacity, dark ? 0.16f : 0.08f, px(5.f),
                     dark ? 0.08f : 0.04f, 0.f, 1.f, clip);
            float inner = std::min(rc.w * 0.56f, std::max(float(tex->w) * dpi, rc.w * 0.44f));
            RectF iconRc{std::round(rc.cx() - inner * .5f), std::round(rc.cy() - inner * .5f),
                         std::round(inner), std::round(inner)};
            drawTexture(tex->srv.Get(), iconRc, kWhite, opacity, clip);
        } else {
            drawTexture(tex->srv.Get(), rc, kWhite, opacity, clip);
        }
    }

    void drawBackdrop(ID3D11RenderTargetView* targetRTV, float alpha) {
        ctx->OMSetRenderTargets(1, &targetRTV, nullptr);
        setViewport(width, height);
        float zero[4]{0.f, 0.f, 0.f, 0.f};
        ctx->ClearRenderTargetView(targetRTV, zero);
        ctx->OMSetBlendState(blendReplace.Get(), nullptr, 0xFFFFFFFF);

        LibCB c{};
        c.viewport[0] = float(width);
        c.viewport[1] = float(height);
        c.viewport[2] = dark ? 1.f : 0.f;
        c.viewport[3] = alpha;
        if (dark) {
            c.fillColor[0] = 0.045f;
            c.fillColor[1] = 0.058f;
            c.fillColor[2] = 0.088f;
            c.fillColor[3] = 0.28f;
        } else {
            c.fillColor[0] = 0.935f;
            c.fillColor[1] = 0.950f;
            c.fillColor[2] = 0.975f;
            c.fillColor[3] = 0.22f;
        }
        updateCB(c);
        ctx->VSSetShader(fullVS.Get(), nullptr, 0);
        ctx->PSSetShader(backdropPS.Get(), nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
        ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        ID3D11ShaderResourceView* bg = blurHalf.srv.Get();
        ctx->PSSetShaderResources(0, 1, &bg);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->Draw(3, 0);
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        ctx->OMSetBlendState(blendPremul.Get(), nullptr, 0xFFFFFFFF);
    }

    void drawSearchPill(float alpha) {
        if (alpha <= 0.001f)
            return;
        bool typing = !query.empty() || !imeComp.empty();
        float glassAlpha = std::clamp(visual.opacity * 0.01f, 0.72f, 1.0f);
        float baseCol[4] = {dark ? 0.09f : 0.96f, dark ? 0.10f : 0.97f, dark ? 0.13f : 0.99f, glassAlpha};
        float bend = std::clamp(float(visual.bend) * 0.85f, 8.f, 26.f);
        float frost = std::max(float(visual.blur) * 1.15f, 4.5f);
        float tint = std::clamp(visual.tint * 0.01f + (typing ? 0.14f : 0.04f), 0.12f, 0.72f);
        drawGlass(m.searchBox, m.searchBox.h * .5f, 2.0f, baseCol, alpha, dark ? 0.24f : 0.13f, px(16.f),
                  bend, frost, tint, typing ? 1.15f : 1.0f, blurHalf.srv.Get());

        // Magnifying glass icon
        float gSize = px(18.f);
        RectF gRc{m.searchBox.x + px(16.f), m.searchBox.cy() - gSize * .5f, gSize, gSize};
        float glyphCol[4] = {dark ? 0.86f : 0.22f, dark ? 0.90f : 0.26f, dark ? 0.96f : 0.34f,
                             typing ? 0.92f : 0.68f};
        drawTexture(searchGlyphSRV.Get(), gRc, glyphCol, alpha);

        float textLeft = gRc.right() + px(10.f);
        float textRight = typing ? m.clearBtn.x - px(6.f) : m.searchBox.right() - px(16.f);
        float textMaxW = std::max(px(40.f), textRight - textLeft);
        RectF textClip{textLeft, m.searchBox.y, textMaxW, m.searchBox.h};

        const float textFont = 15.f;
        if (!typing) {
            float phCol[4] = {dark ? 0.78f : 0.30f, dark ? 0.82f : 0.34f, dark ? 0.88f : 0.42f, 0.66f};
            wstring ph = i18n::tr(L"搜索应用…");
            if (auto* t = getTextTex(ph, textFont, FW_NORMAL, int(std::ceil(textMaxW)),
                                     DT_SINGLELINE | DT_LEFT | DT_NOPREFIX)) {
                RectF rc{std::round(textLeft), std::round(m.searchBox.cy() - t->h * .5f), float(t->w),
                         float(t->h)};
                drawTexture(t->srv.Get(), rc, phCol, alpha, &textClip);
            }
        } else {
            wstring display = query.substr(0, std::min(caret, query.size())) + imeComp +
                              query.substr(std::min(caret, query.size()));
            float fg[4] = {dark ? 0.97f : 0.10f, dark ? 0.98f : 0.12f, dark ? 1.0f : 0.16f, 0.98f};
            if (selectAll && imeComp.empty()) {
                int selW = measurePrefixPx(query, query.size(), textFont, FW_MEDIUM);
                RectF selRc{textLeft, m.searchBox.cy() - px(11.f), std::min(float(selW) + px(4.f), textMaxW),
                            px(22.f)};
                float selFill[4]{0.22f, 0.56f, 0.98f, 0.35f};
                float noRim[4]{0, 0, 0, 0};
                drawCard(selRc, px(4.f), 2.0f, selFill, noRim, alpha, 0.f, 0.f, 0.f, 0.f, 0.f, &textClip);
            }
            if (auto* t = getTextTex(display, textFont, FW_MEDIUM, int(std::ceil(textMaxW)),
                                     DT_SINGLELINE | DT_LEFT | DT_NOPREFIX)) {
                RectF rc{std::round(textLeft), std::round(m.searchBox.cy() - t->h * .5f), float(t->w),
                         float(t->h)};
                drawTexture(t->srv.Get(), rc, fg, alpha, &textClip);
            }

            // Subtle underline under live IME composition string
            if (!imeComp.empty()) {
                int prePx = measurePrefixPx(query, std::min(caret, query.size()), textFont, FW_MEDIUM);
                int compPx = measurePrefixPx(imeComp, imeComp.size(), textFont, FW_MEDIUM);
                RectF ul{textLeft + float(prePx) + 2.f, m.searchBox.cy() + px(11.f), float(compPx), px(1.5f)};
                float ulCol[4]{dark ? 0.54f : 0.12f, dark ? 0.80f : 0.45f, 1.f, 0.9f};
                float noRim[4]{0, 0, 0, 0};
                drawCard(ul, px(0.75f), 2.0f, ulCol, noRim, alpha, 0.f, 0.f, 0.f, 0.f, 0.f, &textClip);
            }

            // Clear button
            float clrHover = hoverValue(HoverKind::ClearBtn, 0);
            float clrCol[4] = {dark ? 0.92f : 0.22f, dark ? 0.95f : 0.26f, dark ? 1.f : 0.34f,
                               0.72f + 0.26f * clrHover};
            float cSize = px(20.f) * (1.f + 0.08f * clrHover);
            RectF cRc{m.clearBtn.cx() - cSize * .5f, m.clearBtn.cy() - cSize * .5f, cSize, cSize};
            drawTexture(clearGlyphSRV.Get(), cRc, clrCol, alpha);
        }

        // Smooth blinking text caret
        if (expandedGroup < 0 && !dismissing) {
            double blinkPhase = std::fmod(std::max(0.0, seconds() - caretOrigin), 1.05);
            if (blinkPhase < 0.62) {
                int beforePx = measurePrefixPx(query, std::min(caret, query.size()), textFont, FW_MEDIUM);
                if (!imeComp.empty())
                    beforePx += measurePrefixPx(imeComp, imeComp.size(), textFont, FW_MEDIUM);
                float cxPos = std::min(textLeft + float(beforePx) + 2.f, textRight - px(2.f));
                RectF caretRc{cxPos, m.searchBox.cy() - px(10.f), std::max(1.5f, px(1.8f)), px(20.f)};
                float cFill[4]{dark ? 0.48f : 0.08f, dark ? 0.78f : 0.44f, 1.0f, 0.95f};
                float noRim[4]{0, 0, 0, 0};
                drawCard(caretRc, px(0.9f), 2.0f, cFill, noRim, alpha);
            }
        }
    }

    void drawMainCategoryGrid(float alpha) {
        if (alpha <= 0.001f)
            return;
        bool inFlight = dismissing || openSpring.value < 0.995f;
        if (!inFlight) {
            for (const auto& cs : cardSprings) {
                if (std::fabs(cs.value - 1.f) > 0.002f) {
                    inFlight = true;
                    break;
                }
            }
        }
        RectF clip{0.f, m.gridTop - px(18.f), float(width),
                   inFlight ? (float(height) - (m.gridTop - px(18.f))) : (m.gridBottom - m.gridTop + px(36.f))};
        float cy = (m.gridTop + m.gridBottom) * .5f;

        if (loading && groups.empty()) {
            float txt[4] = {dark ? 0.88f : 0.22f, dark ? 0.91f : 0.26f, dark ? 0.96f : 0.34f, 0.82f};
            drawLabel(i18n::tr(L"正在加载应用…"), (float(width) - px(280.f)) * .5f, cy - px(14.f), px(280.f),
                      16.f, FW_MEDIUM, txt, alpha * std::clamp(openSpring.value * 1.4f, 0.f, 1.f));
            return;
        }

        // Bottom-right launch anchor (aligned with the Dock App Library entry region)
        float originX = float(width) * 0.88f;
        float originY = float(height) * 1.06f;

        for (int g = 0; g < int(groups.size()); ++g) {
            float t = (g < int(cardSprings.size())) ? cardSprings[g].value : openSpring.value;
            float tClamped = std::clamp(t, 0.f, 1.f);
            float cardFade = std::clamp(tClamped * 2.15f, 0.f, 1.f);
            cardFade = cardFade * cardFade * (3.f - 2.f * cardFade);

            // While this category is expanded into the modal, smoothly hide the source card
            float cardAlpha = alpha * cardFade;
            if (g == lastExpandedGroup && modalSpring.value > 0.02f)
                cardAlpha *= std::clamp(1.f - modalSpring.value * 2.2f, 0.f, 1.f);
            if (cardAlpha <= 0.001f)
                continue;

            auto rawCard = mainCardRect(g);
            float cardScale = 1.f;
            RectF card = rawCard;
            if (std::fabs(t - 1.f) > 0.0005f) {
                float inv = 1.f - t;
                float dx = originX - rawCard.cx();
                float dy = originY - rawCard.cy();
                float offX = (0.26f * dx + px(110.f)) * inv;
                float offY = (0.28f * dy + px(210.f)) * inv - px(22.f) * inv * tClamped;
                cardScale = std::max(0.15f, 0.56f + 0.44f * t);
                float ncx = rawCard.cx() + offX;
                float ncy = rawCard.cy() + offY;
                float nw = rawCard.w * cardScale;
                float nh = rawCard.h * cardScale;
                card = {ncx - nw * 0.5f, ncy - nh * 0.5f, nw, nh};
            }
            if (card.bottom() + m.titleGap * cardScale + m.titleH < clip.y || card.y > clip.bottom())
                continue;

            float miniHover = hoverValue(HoverKind::MainMini, g);

            // Apple continuous squircle (n = 3.25) Liquid Glass category card reusing Dock glass optics
            float glassAlpha = std::clamp(visual.opacity * 0.01f, 0.72f, 1.0f);
            float baseCol[4] = {dark ? (0.10f + 0.03f * miniHover) : 0.96f,
                                dark ? (0.11f + 0.03f * miniHover) : 0.97f,
                                dark ? (0.15f + 0.04f * miniHover) : 0.99f, glassAlpha};
            float bend = std::clamp(float(visual.bend) * 1.05f, 10.f, 30.f);
            float frost = std::max(float(visual.blur) * 1.35f, 5.5f);
            float tint = std::clamp(visual.tint * 0.01f + (dark ? 0.06f : 0.02f) + 0.06f * miniHover,
                                    0.12f, 0.68f);
            drawGlass(card, card.w * 0.2237f, 3.25f, baseCol, cardAlpha, dark ? 0.28f : 0.14f, px(18.f),
                      bend, frost, tint, 1.0f + 0.22f * miniHover, blurHalf.srv.Get(), &clip);

            const auto& grp = groups[g];
            // 3 large icons (top-left, top-right, bottom-left)
            int bigCount = std::min(3, int(grp.appIndices.size()));
            for (int s = 0; s < bigCount; ++s) {
                auto qRect = cardQuadrantRect(card, s);
                float h = hoverValue(HoverKind::MainIcon, g, s);
                drawAppIcon(grp.appIndices[s], qRect, cardAlpha, 1.f + 0.085f * h, &clip);
            }

            // Bottom-right 2x2 mini-grid (when >= 4 apps)
            if (grp.appIndices.size() >= 4) {
                auto miniArea = cardQuadrantRect(card, 3);
                float mScale = 1.f + 0.055f * miniHover;
                if (mScale > 1.001f) {
                    float nw = miniArea.w * mScale, nh = miniArea.h * mScale;
                    miniArea = {miniArea.cx() - nw * .5f, miniArea.cy() - nh * .5f, nw, nh};
                }
                if (miniHover > 0.01f) {
                    float miniPad = miniArea.w * 0.07f;
                    RectF miniBg{miniArea.x - miniPad, miniArea.y - miniPad, miniArea.w + 2.f * miniPad,
                                 miniArea.h + 2.f * miniPad};
                    float mFill[4]{dark ? 1.f : 0.14f, dark ? 1.f : 0.18f, dark ? 1.f : 0.28f,
                                   (dark ? 0.11f : 0.07f) * miniHover};
                    float mRim[4]{1.f, 1.f, 1.f, (dark ? 0.18f : 0.36f) * miniHover};
                    drawCard(miniBg, miniBg.w * 0.2237f, 3.25f, mFill, mRim, cardAlpha, 0.f, 0.f, 0.03f, 0.f,
                             1.f, &clip);
                }
                int miniCount = std::min(4, int(grp.appIndices.size()) - 3);
                for (int sub = 0; sub < miniCount; ++sub) {
                    auto slot = cardMiniSlotRect(miniArea, sub);
                    drawAppIcon(grp.appIndices[3 + sub], slot, cardAlpha, 1.f, &clip);
                }
            }

            // Category label beneath card
            float titleCol[4] = {dark ? 0.96f : 0.11f, dark ? 0.97f : 0.14f, dark ? 1.0f : 0.20f, 0.96f};
            drawLabel(grp.title, card.x - px(8.f), card.bottom() + m.titleGap * cardScale,
                      card.w + px(16.f), 14.5f, FW_SEMIBOLD, titleCol, cardAlpha,
                      DT_SINGLELINE | DT_END_ELLIPSIS | DT_CENTER | DT_NOPREFIX, &clip, true);
        }

        // Thin unobtrusive scroll indicator when main grid overflows
        if (mainScrollMax > 1.f) {
            float viewH = m.gridBottom - m.gridTop;
            float thumbH = std::max(px(36.f), viewH * (viewH / (viewH + mainScrollMax)));
            float ratio = mainScrollSpring.value / mainScrollMax;
            RectF bar{float(width) - px(10.f), m.gridTop + ratio * (viewH - thumbH), px(4.f), thumbH};
            float bFill[4]{dark ? 1.f : 0.15f, dark ? 1.f : 0.18f, dark ? 1.f : 0.24f, 0.30f};
            float noRim[4]{0, 0, 0, 0};
            drawCard(bar, px(2.f), 2.0f, bFill, noRim, alpha);
        }
    }

    void drawSearchResultsGrid(float alpha) {
        if (alpha <= 0.001f)
            return;
        RectF clip{0.f, m.gridTop - px(6.f), float(width), m.gridBottom - m.gridTop + px(12.f)};
        if (searchHits.empty()) {
            float col[4] = {dark ? 0.84f : 0.26f, dark ? 0.88f : 0.30f, dark ? 0.94f : 0.38f, 0.80f};
            drawLabel(i18n::tr(L"未找到匹配的应用"), (float(width) - px(320.f)) * .5f,
                      m.gridTop + px(96.f), px(320.f), 16.f, FW_MEDIUM, col, alpha);
            return;
        }
        float scale = 0.96f + 0.04f * searchSpring.value;
        float cx = float(width) * .5f;
        float cy = m.gridTop + px(160.f);

        for (int i = 0; i < int(searchHits.size()); ++i) {
            auto rawCell = searchAppCellRect(i);
            if (rawCell.bottom() < clip.y || rawCell.y > clip.bottom())
                continue;
            auto rawIcon = searchAppIconRect(i);
            auto adjust = [&](const RectF& r) -> RectF {
                return {cx + (r.x - cx) * scale, cy + (r.y - cy) * scale, r.w * scale, r.h * scale};
            };
            auto cell = adjust(rawCell);
            auto iconRc = adjust(rawIcon);
            float h = hoverValue(HoverKind::SearchApp, i);
            bool sel = (i == searchSelected);
            if (h > 0.01f || sel) {
                float hi = std::max(h, sel ? 0.55f : 0.f);
                float fill[4]{dark ? 1.f : 0.14f, dark ? 1.f : 0.36f, dark ? 1.f : 0.82f,
                              (dark ? 0.14f : 0.12f) * hi};
                float rim[4]{dark ? 1.f : 0.22f, dark ? 1.f : 0.48f, dark ? 1.f : 0.95f,
                             (dark ? 0.24f : 0.26f) * hi};
                drawCard(cell, px(16.f), 3.25f, fill, rim, alpha, 0.f, 0.f, 0.03f, 0.f, 1.f, &clip);
            }
            int appIdx = searchHits[i].appIndex;
            drawAppIcon(appIdx, iconRc, alpha, 1.f + 0.075f * h, &clip);
            float txt[4] = {dark ? 0.96f : 0.10f, dark ? 0.97f : 0.13f, dark ? 1.0f : 0.18f, 0.95f};
            drawLabel(apps[appIdx].displayName, cell.x + px(4.f), iconRc.bottom() + px(8.f),
                      cell.w - px(8.f), 12.5f, FW_MEDIUM, txt, alpha,
                      DT_SINGLELINE | DT_END_ELLIPSIS | DT_CENTER | DT_NOPREFIX, &clip, true);
        }
    }

    void drawExpandedCategoryModal(float openAlpha) {
        int g = expandedGroup >= 0 ? expandedGroup : lastExpandedGroup;
        if (g < 0 || g >= int(groups.size()) || modalSpring.value <= 0.005f)
            return;
        float t = std::clamp(modalSpring.value, 0.f, 1.15f);
        RectF panel = lerpRect(expandedOriginRect, m.modalPanel, t);
        float panelAlpha = std::clamp(modalSpring.value * 1.4f, 0.f, 1.f) * openAlpha;

        // Centered rounded Squircle Liquid Glass panel refracting the blurred main grid behind it
        float cornerR = std::lerp(expandedOriginRect.w * 0.2237f, px(38.f), std::clamp(t, 0.f, 1.f));
        float glassAlpha = std::clamp(visual.opacity * 0.01f, 0.78f, 1.0f);
        float baseCol[4] = {dark ? 0.09f : 0.97f, dark ? 0.10f : 0.98f, dark ? 0.14f : 0.995f, glassAlpha};
        float bend = std::clamp(float(visual.bend) * 1.15f, 12.f, 32.f);
        float frost = std::max(float(visual.blur) * 1.6f, 7.0f);
        float tint = std::clamp(visual.tint * 0.01f + (dark ? 0.16f : 0.12f), 0.22f, 0.76f);
        drawGlass(panel, cornerR, 3.25f, baseCol, panelAlpha, dark ? 0.40f : 0.18f, px(28.f),
                  bend, frost, tint, 1.08f, sceneHalf.srv.Get());

        float contentAlpha = std::clamp((modalSpring.value - 0.18f) / 0.65f, 0.f, 1.f) * openAlpha;
        if (contentAlpha <= 0.001f)
            return;

        // Category title floating above the centered glass panel
        float titleCol[4] = {dark ? 0.98f : 0.08f, dark ? 0.99f : 0.11f, dark ? 1.0f : 0.16f, 0.98f};
        drawLabel(groups[g].title, panel.x, panel.y - px(52.f), panel.w, 26.f,
                  FW_BOLD, titleCol, contentAlpha);

        RectF clip{panel.x + px(8.f), panel.y + px(12.f), panel.w - px(16.f), panel.h - px(24.f)};
        const auto& grp = groups[g];
        for (int i = 0; i < int(grp.appIndices.size()); ++i) {
            auto cell = modalAppCellRect(panel, i);
            if (cell.bottom() < clip.y || cell.y > clip.bottom())
                continue;
            auto iconRc = modalAppIconRect(panel, i);
            float h = hoverValue(HoverKind::ModalApp, i);
            if (h > 0.01f) {
                float hFill[4]{dark ? 1.f : 0.12f, dark ? 1.f : 0.32f, dark ? 1.f : 0.72f,
                               (dark ? 0.13f : 0.10f) * h};
                float hRim[4]{dark ? 1.f : 0.25f, dark ? 1.f : 0.48f, dark ? 1.f : 0.88f,
                              (dark ? 0.22f : 0.22f) * h};
                drawCard(cell, px(16.f), 3.25f, hFill, hRim, contentAlpha, 0.f, 0.f, 0.03f, 0.f, 1.f, &clip);
            }
            int appIdx = grp.appIndices[i];
            drawAppIcon(appIdx, iconRc, contentAlpha, 1.f + 0.08f * h, &clip);
            float txt[4] = {dark ? 0.96f : 0.10f, dark ? 0.97f : 0.13f, dark ? 1.0f : 0.18f, 0.95f};
            drawLabel(apps[appIdx].displayName, cell.x + px(4.f), iconRc.bottom() + px(7.f),
                      cell.w - px(8.f), 12.5f, FW_MEDIUM, txt, contentAlpha,
                      DT_SINGLELINE | DT_END_ELLIPSIS | DT_CENTER | DT_NOPREFIX, &clip, true);
        }

        // Subtle scrollbar inside modal when overflowing
        if (modalScrollMax > 1.f) {
            float trackH = panel.h - px(48.f);
            float thumbH = std::max(px(32.f), trackH * (panel.h / (panel.h + modalScrollMax)));
            float ratio = modalScrollSpring.value / modalScrollMax;
            RectF bar{panel.right() - px(10.f), panel.y + px(24.f) + ratio * (trackH - thumbH), px(4.f),
                      thumbH};
            float bFill[4]{dark ? 1.f : 0.12f, dark ? 1.f : 0.15f, dark ? 1.f : 0.22f, 0.34f};
            float noRim[4]{0, 0, 0, 0};
            drawCard(bar, px(2.f), 2.0f, bFill, noRim, contentAlpha);
        }
    }

    void renderToTarget(ID3D11RenderTargetView* targetRTV) {
        if (!dev || !ctx || !targetRTV)
            return;

        float rawOpen = std::clamp(openSpring.value * 1.35f, 0.f, 1.f);
        float openAlpha = rawOpen * rawOpen * (3.f - 2.f * rawOpen);
        float searchT = std::clamp(searchSpring.value, 0.f, 1.f);
        bool useModalBlur = modalSpring.value > 0.005f;

        if (useModalBlur) {
            // Render backdrop + receding main grid into sceneRT, blur with Dual Kawase, composite behind modal
            drawBackdrop(sceneRT.rtv.Get(), openAlpha);
            drawSearchPill(openAlpha * (1.f - std::clamp(modalSpring.value * 1.5f, 0.f, 1.f)));
            drawMainCategoryGrid(1.f - searchT);

            runKawasePass(sceneRT.srv.Get(), width, height, sceneHalf, kawaseDownPS.Get(), 1.3f);
            runKawasePass(sceneHalf.srv.Get(), sceneHalf.w, sceneHalf.h, sceneQuarter, kawaseDownPS.Get(),
                          2.1f);
            runKawasePass(sceneQuarter.srv.Get(), sceneQuarter.w, sceneQuarter.h, sceneHalf, kawaseUpPS.Get(),
                          1.9f);

            ctx->OMSetRenderTargets(1, &targetRTV, nullptr);
            setViewport(width, height);
            float zero[4]{0.f, 0.f, 0.f, 0.f};
            ctx->ClearRenderTargetView(targetRTV, zero);
            ctx->OMSetBlendState(blendReplace.Get(), nullptr, 0xFFFFFFFF);

            LibCB c{};
            c.viewport[0] = float(width);
            c.viewport[1] = float(height);
            c.viewport[2] = dark ? 1.f : 0.f;
            c.viewport[3] = 1.f;
            c.extra[1] = std::clamp(modalSpring.value, 0.f, 1.f);
            c.extra[2] = (dark ? 0.28f : 0.14f) * std::clamp(modalSpring.value, 0.f, 1.f);
            updateCB(c);
            ctx->VSSetShader(fullVS.Get(), nullptr, 0);
            ctx->PSSetShader(compositePS.Get(), nullptr, 0);
            ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
            ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
            ID3D11ShaderResourceView* srvs[2]{sceneRT.srv.Get(), sceneHalf.srv.Get()};
            ctx->PSSetShaderResources(0, 2, srvs);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->Draw(3, 0);
            ID3D11ShaderResourceView* nulls[2]{nullptr, nullptr};
            ctx->PSSetShaderResources(0, 2, nulls);

            ctx->OMSetBlendState(blendPremul.Get(), nullptr, 0xFFFFFFFF);
            drawExpandedCategoryModal(openAlpha);
        } else {
            drawBackdrop(targetRTV, openAlpha);
            drawSearchPill(openAlpha);
            if (1.f - searchT > 0.005f)
                drawMainCategoryGrid(1.f - searchT);
            if (searchT > 0.005f)
                drawSearchResultsGrid(openAlpha * searchT);
        }
    }

    void renderFrame() {
        if (!swap || !backRTV)
            return;
        renderToTarget(backRTV.Get());
        HRESULT hr = swap->Present(0, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            destroyGpu();
            dismiss();
        }
    }

    // ========================================================================
    // Interaction Actions
    // ========================================================================

    void markDirty() {
        dirty = true;
        if (visible && nextFrame >= 1e29)
            nextFrame = seconds();
    }

    void launchAppAndDismiss(int appIndex) {
        if (appIndex < 0 || appIndex >= int(apps.size()))
            return;
        Pin pin = apps[appIndex].pin;
        dismiss();
        if (callbacks.launch)
            callbacks.launch(pin);
    }

    void openCategory(int groupIdx) {
        if (groupIdx < 0 || groupIdx >= int(groups.size()))
            return;
        expandedGroup = groupIdx;
        lastExpandedGroup = groupIdx;
        expandedOriginRect = mainCardRect(groupIdx);
        modalScrollGoal = 0.f;
        modalScrollSpring = {};
        computeMetrics();
        markDirty();
    }

    void closeCategory() {
        if (expandedGroup < 0)
            return;
        if (expandedGroup < int(groups.size()))
            expandedOriginRect = mainCardRect(expandedGroup);
        expandedGroup = -1;
        markDirty();
    }

    void showAppContextMenu(int appIndex, POINT clientPt) {
        if (appIndex < 0 || appIndex >= int(apps.size()))
            return;
        auto& app = apps[appIndex];
        bool alreadyPinned = callbacks.isPinned ? callbacks.isPinned(app.pin) : app.pinned;
        app.pinned = alreadyPinned;

        HMENU menu = CreatePopupMenu();
        if (!menu)
            return;
        AppendMenuW(menu, MF_STRING, 1, i18n::tr(L"打开"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (alreadyPinned ? MF_GRAYED : 0), 2,
                    i18n::tr(alreadyPinned ? L"已固定到程序坞" : L"固定到程序坞"));

        POINT screenPt = clientPt;
        ClientToScreen(hwnd, &screenPt);
        contextMenuOpen = true;
        int cmd = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, screenPt.x,
                                   screenPt.y, hwnd, nullptr);
        DestroyMenu(menu);
        contextMenuOpen = false;

        if (cmd == 1) {
            launchAppAndDismiss(appIndex);
        } else if (cmd == 2) {
            if (callbacks.pinToDock)
                callbacks.pinToDock(app.pin);
            app.pinned = true;
            if (visible && !dismissing) {
                SetForegroundWindow(hwnd);
                SetFocus(hwnd);
            }
            markDirty();
        } else if (visible && !dismissing) {
            SetForegroundWindow(hwnd);
            SetFocus(hwnd);
        }
    }

    void handleLeftClick(POINT pt) {
        auto hit = hitTest(pt);
        if (hit.kind == HoverKind::ClearBtn) {
            query.clear();
            imeComp.clear();
            caret = 0;
            selectAll = false;
            caretOrigin = seconds();
            updateSearch();
            computeMetrics();
            markDirty();
            return;
        }
        if (hit.onSearchBox) {
            // Place caret cleanly at end of query
            caret = query.size();
            selectAll = false;
            caretOrigin = seconds();
            markDirty();
            return;
        }
        if (expandedGroup >= 0) {
            if (hit.kind == HoverKind::ModalApp && expandedGroup < int(groups.size())) {
                const auto& grp = groups[expandedGroup];
                if (hit.primary >= 0 && hit.primary < int(grp.appIndices.size()))
                    launchAppAndDismiss(grp.appIndices[hit.primary]);
                return;
            }
            if (!hit.onModalPanel)
                closeCategory();
            return;
        }
        if (!query.empty() || !imeComp.empty()) {
            if (hit.kind == HoverKind::SearchApp && hit.primary >= 0 &&
                hit.primary < int(searchHits.size())) {
                launchAppAndDismiss(searchHits[hit.primary].appIndex);
                return;
            }
            dismiss();
            return;
        }
        if (hit.kind == HoverKind::MainIcon && hit.primary >= 0 && hit.primary < int(groups.size())) {
            const auto& grp = groups[hit.primary];
            if (hit.secondary >= 0 && hit.secondary < int(grp.appIndices.size()))
                launchAppAndDismiss(grp.appIndices[hit.secondary]);
            return;
        }
        if (hit.kind == HoverKind::MainMini || hit.onCardBody) {
            int g = hit.kind == HoverKind::MainMini ? hit.primary : hit.cardCategory;
            openCategory(g);
            return;
        }
        // Clicking empty space smoothly dismisses App Library
        dismiss();
    }

    void handleRightClick(POINT pt) {
        auto hit = hitTest(pt);
        if (hit.kind == HoverKind::MainIcon && hit.primary >= 0 && hit.primary < int(groups.size())) {
            const auto& grp = groups[hit.primary];
            if (hit.secondary >= 0 && hit.secondary < int(grp.appIndices.size()))
                showAppContextMenu(grp.appIndices[hit.secondary], pt);
            return;
        }
        if (hit.kind == HoverKind::ModalApp && expandedGroup >= 0 && expandedGroup < int(groups.size())) {
            const auto& grp = groups[expandedGroup];
            if (hit.primary >= 0 && hit.primary < int(grp.appIndices.size()))
                showAppContextMenu(grp.appIndices[hit.primary], pt);
            return;
        }
        if (hit.kind == HoverKind::SearchApp && hit.primary >= 0 && hit.primary < int(searchHits.size())) {
            showAppContextMenu(searchHits[hit.primary].appIndex, pt);
            return;
        }
    }

    void insertText(const wstring& text) {
        if (text.empty())
            return;
        if (expandedGroup >= 0)
            closeCategory();
        if (selectAll) {
            query.clear();
            caret = 0;
            selectAll = false;
        }
        caret = std::min(caret, query.size());
        query.insert(caret, text);
        caret += text.size();
        caretOrigin = seconds();
        updateSearch();
        computeMetrics();
        markDirty();
    }

    void handleKeyDown(WPARAM vk) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (vk == VK_ESCAPE) {
            if (expandedGroup >= 0) {
                closeCategory();
            } else if (!query.empty() || !imeComp.empty()) {
                query.clear();
                imeComp.clear();
                caret = 0;
                selectAll = false;
                updateSearch();
                computeMetrics();
                markDirty();
            } else {
                dismiss();
            }
            return;
        }
        if (vk == VK_RETURN) {
            if ((!query.empty() || !imeComp.empty()) && searchSelected >= 0 &&
                searchSelected < int(searchHits.size())) {
                launchAppAndDismiss(searchHits[searchSelected].appIndex);
            }
            return;
        }
        if (ctrl && vk == 'A') {
            if (!query.empty()) {
                selectAll = true;
                caret = query.size();
                markDirty();
            }
            return;
        }
        if (ctrl && vk == 'V') {
            if (OpenClipboard(hwnd)) {
                if (HANDLE hData = GetClipboardData(CF_UNICODETEXT)) {
                    if (auto* text = static_cast<const wchar_t*>(GlobalLock(hData))) {
                        wstring clean;
                        for (const wchar_t* p = text; *p && clean.size() < 64; ++p)
                            if (*p >= 0x20)
                                clean.push_back(*p);
                        GlobalUnlock(hData);
                        insertText(clean);
                    }
                }
                CloseClipboard();
            }
            return;
        }
        if (vk == VK_BACK) {
            if (selectAll || ctrl) {
                query.clear();
                caret = 0;
                selectAll = false;
            } else if (caret > 0 && caret <= query.size()) {
                query.erase(caret - 1, 1);
                --caret;
            }
            caretOrigin = seconds();
            updateSearch();
            computeMetrics();
            markDirty();
            return;
        }
        if (vk == VK_DELETE) {
            if (selectAll) {
                query.clear();
                caret = 0;
                selectAll = false;
            } else if (caret < query.size()) {
                query.erase(caret, 1);
            }
            caretOrigin = seconds();
            updateSearch();
            computeMetrics();
            markDirty();
            return;
        }
        if (!query.empty()) {
            if (vk == VK_LEFT && caret > 0) {
                selectAll = false;
                --caret;
                caretOrigin = seconds();
                markDirty();
            } else if (vk == VK_RIGHT && caret < query.size()) {
                selectAll = false;
                ++caret;
                caretOrigin = seconds();
                markDirty();
            } else if (vk == VK_HOME) {
                selectAll = false;
                caret = 0;
                caretOrigin = seconds();
                markDirty();
            } else if (vk == VK_END) {
                selectAll = false;
                caret = query.size();
                caretOrigin = seconds();
                markDirty();
            } else if ((vk == VK_DOWN || vk == VK_UP) && !searchHits.empty()) {
                int delta = vk == VK_DOWN ? m.searchCols : -m.searchCols;
                searchSelected = std::clamp(searchSelected + delta, 0, int(searchHits.size()) - 1);
                markDirty();
            }
        }
    }

    void positionImeWindow() {
        if (HIMC imc = ImmGetContext(hwnd)) {
            int beforePx = measurePrefixPx(query, std::min(caret, query.size()), 15.f, FW_MEDIUM);
            POINT pt{LONG(m.searchBox.x + px(44.f) + float(beforePx)), LONG(m.searchBox.bottom() + px(4.f))};
            COMPOSITIONFORM cf{};
            cf.dwStyle = CFS_POINT;
            cf.ptCurrentPos = pt;
            ImmSetCompositionWindow(imc, &cf);
            CANDIDATEFORM cand{};
            cand.dwIndex = 0;
            cand.dwStyle = CFS_CANDIDATEPOS;
            cand.ptCurrentPos = pt;
            ImmSetCandidateWindow(imc, &cand);
            ImmReleaseContext(hwnd, imc);
        }
    }

    // ========================================================================
    // Lifecycle & Main-Loop Frame Advancement
    // ========================================================================

    bool ensureWindow(const RECT& rc) {
        if (!hwnd) {
            WNDCLASSW wc{};
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpfnWndProc = wndProc;
            wc.lpszClassName = kLibraryClass;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            RegisterClassW(&wc);
            hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
                                   kLibraryClass, L"PrismDock App Library", WS_POPUP, rc.left, rc.top,
                                   rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, wc.hInstance,
                                   this);
            if (!hwnd)
                return false;
        } else {
            SetWindowPos(hwnd, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return true;
    }

    bool open(HMONITOR mon, HWND dockWnd, bool isDark, bool shouldAnimate, const DockVisual& vis, int refreshHz,
              float scaleDpi, Callbacks cbs) {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoW(mon, &mi))
            return false;

        monitor = mon;
        ownerDock = dockWnd;
        monitorRect = mi.rcMonitor;
        dark = isDark;
        animate = shouldAnimate;
        visual = vis;
        if (squircleIcons != vis.squircleIcons)
            iconCache.clear();
        squircleIcons = vis.squircleIcons;
        hz = std::clamp(refreshHz, 30, 240);
        dpi = std::max(1.f, scaleDpi);
        callbacks = std::move(cbs);

        int w = monitorRect.right - monitorRect.left;
        int h = monitorRect.bottom - monitorRect.top;
        if (w <= 0 || h <= 0)
            return false;
        if (!ensureWindow(monitorRect))
            return false;
        if (!ensureTargets(w, h, true))
            return false;

        // Capture triggering monitor BEFORE showing the window so we never self-capture
        captureDesktop(monitorRect);

        // Reset interactive state
        query.clear();
        imeComp.clear();
        caret = 0;
        selectAll = false;
        expandedGroup = -1;
        lastExpandedGroup = -1;
        mainScrollGoal = modalScrollGoal = searchScrollGoal = 0.f;
        mainScrollSpring = modalScrollSpring = searchScrollSpring = {};
        hoverSprings.clear();
        hoverHit = {};

        openSpring = animate ? Motion{0.f, 0.f} : Motion{1.f, 0.f};
        modalSpring = {};
        searchSpring = {};
        dismissAt = 0.0;

        // Hot-reload custom category overrides & refresh pin states immediately
        refreshCustomCategories();
        if (catalogLoaded) {
            rebuildGroups();
        }
        cardSprings.assign(groups.size(), animate ? Motion{0.f, 0.f} : Motion{1.f, 0.f});
        if (!catalogLoaded || seconds() - catalogTimestamp > kCatalogRefreshSec) {
            startAsyncEnumeration();
        }
        computeMetrics();

        visible = true;
        dismissing = false;
        openedAt = seconds();
        caretOrigin = openedAt;
        lastTick = openedAt;
        nextFrame = openedAt;

        // Present initial frame before showing window to eliminate any blank frame
        renderFrame();
        SetWindowPos(hwnd, HWND_TOPMOST, monitorRect.left, monitorRect.top, w, h, SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        if (callbacks.onStateChanged)
            callbacks.onStateChanged();
        return true;
    }

    void dismiss() {
        if (!visible || dismissing)
            return;
        dismissing = true;
        dismissAt = seconds();
        imeComp.clear();
        if (!animate) {
            finishHide();
            return;
        }
        markDirty();
    }

    void finishHide() {
        visible = false;
        dismissing = false;
        expandedGroup = -1;
        lastExpandedGroup = -1;
        openSpring = {};
        modalSpring = {};
        searchSpring = {};
        cardSprings.clear();
        nextFrame = 1e30;
        if (hwnd)
            ShowWindow(hwnd, SW_HIDE);
        if (callbacks.onStateChanged)
            callbacks.onStateChanged();
    }

    double advance(double now) {
        if (!visible)
            return 1e30;

        drainWorkerMessages();

        // Blinking caret transitions at 0.62s and 1.05s without wasting idle GPU frames
        bool caretActive = !dismissing && expandedGroup < 0;
        double nextCaretWake = 1e30;
        if (caretActive) {
            double phase = std::fmod(std::max(0.0, now - caretOrigin), 1.05);
            bool caretVis = phase < 0.62;
            if (caretVis != lastCaretVisible) {
                lastCaretVisible = caretVis;
                dirty = true;
            }
            nextCaretWake = now + (caretVis ? (0.62 - phase) : (1.05 - phase)) + 0.005;
        }
        if (nextFrame > now && !dirty)
            return std::min(nextFrame, nextCaretWake);

        double dt = now - lastTick;
        if (dt <= 0.0 || dt > 0.1)
            dt = 1.0 / double(hz);
        lastTick = now;

        bool moving = false;
        moving |= openSpring.step(dismissing ? 0.f : 1.f, dt, animate, dismissing ? 22.f : 18.f,
                                  dismissing ? 0.f : 6.f);

        // Per-card diagonal cascade spring from bottom-right (open) and sweeping back down-right (dismiss)
        if (cardSprings.size() != groups.size())
            cardSprings.resize(groups.size(), dismissing ? Motion{0.f, 0.f} : Motion{0.f, 0.f});
        int cols = std::max(1, m.cols);
        int visibleRows = std::min(4, (int(groups.size()) + cols - 1) / cols);
        int maxDiag = std::max(0, (visibleRows - 1) + (cols - 1));
        double openElapsed = std::max(0.0, now - openedAt);
        double dismissElapsed = dismissing ? std::max(0.0, now - dismissAt) : 0.0;
        float maxCardVal = 0.f;
        for (int g = 0; g < int(cardSprings.size()); ++g) {
            int row = g / cols;
            int col = g % cols;
            if (!dismissing) {
                double delay = std::min(0.24, row * 0.032 + col * 0.022);
                if (!animate || openElapsed >= delay)
                    moving |= cardSprings[g].step(1.f, dt, animate, 15.5f, 8.5f);
                else
                    moving = true;
            } else {
                int diag = std::min(row + col, maxDiag);
                double delay = std::min(0.09, double(maxDiag - diag) * 0.014);
                if (!animate || dismissElapsed >= delay)
                    moving |= cardSprings[g].step(0.f, dt, animate, 26.f, 0.f);
                else
                    moving = true;
            }
            maxCardVal = std::max(maxCardVal, cardSprings[g].value);
        }

        moving |= modalSpring.step(expandedGroup >= 0 ? 1.f : 0.f, dt, animate,
                                   expandedGroup >= 0 ? 20.f : 25.f, expandedGroup >= 0 ? 9.5f : 0.f);
        bool searching = !query.empty() || !imeComp.empty();
        moving |= searchSpring.step(searching ? 1.f : 0.f, dt, animate, 24.f, 0.f);
        moving |= mainScrollSpring.step(mainScrollGoal, dt, animate, 24.f, 0.f);
        moving |= modalScrollSpring.step(modalScrollGoal, dt, animate, 24.f, 0.f);
        moving |= searchScrollSpring.step(searchScrollGoal, dt, animate, 24.f, 0.f);

        // Advance per-item hover springs and prune settled-at-zero entries
        uint64_t activeKey =
            hoverHit.kind != HoverKind::None ? hoverKey(hoverHit.kind, hoverHit.primary, hoverHit.secondary) : 0;
        if (activeKey != 0)
            hoverSprings.try_emplace(activeKey, Motion{0.f, 0.f});
        for (auto it = hoverSprings.begin(); it != hoverSprings.end();) {
            float goal = (it->first == activeKey) ? 1.f : 0.f;
            bool mHover = it->second.step(goal, dt, animate, 30.f, 10.f);
            moving |= mHover;
            if (!mHover && goal == 0.f && it->second.value <= 0.001f)
                it = hoverSprings.erase(it);
            else
                ++it;
        }

        if (dismissing && openSpring.value <= 0.004f && (maxCardVal <= 0.015f || dismissElapsed > 0.34)) {
            finishHide();
            return 1e30;
        }

        if (expandedGroup < 0 && modalSpring.value <= 0.004f)
            lastExpandedGroup = -1;

        dirty = false;
        renderFrame();

        if (moving) {
            double frame = 1.0 / double(hz);
            nextFrame = (nextFrame > 0 && now - nextFrame < frame * .25 ? nextFrame : now) + frame;
            return nextFrame;
        }
        nextFrame = 1e30;
        return nextCaretWake;
    }

    // ========================================================================
    // Win32 Window Procedure
    // ========================================================================

    LRESULT handleMessage(HWND h, UINT msg, WPARAM w, LPARAM l) {
        switch (msg) {
        case MSG_CATALOG_READY:
        case MSG_ICONS_READY:
            drainWorkerMessages();
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE && visible && !dismissing && !contextMenuOpen &&
                seconds() - openedAt > 0.15) {
                dismiss();
            }
            return 0;
        case WM_MOUSEMOVE: {
            mousePt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto nextHit = hitTest(mousePt);
            bool onGlass = nextHit.onSearchBox || nextHit.onCardBody || nextHit.onModalPanel ||
                           hoverHit.onSearchBox || hoverHit.onCardBody || hoverHit.onModalPanel;
            if (onGlass || nextHit.kind != hoverHit.kind || nextHit.primary != hoverHit.primary ||
                nextHit.secondary != hoverHit.secondary) {
                hoverHit = nextHit;
                markDirty();
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            handleLeftClick(pt);
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            handleRightClick(pt);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(w);
            float step = -float(delta) / float(WHEEL_DELTA) * px(72.f);
            if (expandedGroup >= 0) {
                modalScrollGoal = std::clamp(modalScrollGoal + step, 0.f, modalScrollMax);
            } else if (!query.empty() || !imeComp.empty()) {
                searchScrollGoal = std::clamp(searchScrollGoal + step, 0.f, searchScrollMax);
            } else {
                mainScrollGoal = std::clamp(mainScrollGoal + step, 0.f, mainScrollMax);
            }
            markDirty();
            return 0;
        }
        case WM_KEYDOWN:
            handleKeyDown(w);
            return 0;
        case WM_CHAR:
            if (w >= 0x20 && w != 0x7F && !(GetKeyState(VK_CONTROL) & 0x8000)) {
                wstring ch(1, wchar_t(w));
                insertText(ch);
            }
            return 0;
        case WM_IME_STARTCOMPOSITION:
            positionImeWindow();
            return 0;
        case WM_IME_COMPOSITION: {
            HIMC imc = ImmGetContext(h);
            if (imc) {
                if (l & GCS_COMPSTR) {
                    LONG bytes = ImmGetCompositionStringW(imc, GCS_COMPSTR, nullptr, 0);
                    if (bytes > 0) {
                        imeComp.resize(size_t(bytes) / sizeof(wchar_t));
                        ImmGetCompositionStringW(imc, GCS_COMPSTR, imeComp.data(), DWORD(bytes));
                    } else {
                        imeComp.clear();
                    }
                    if (!imeComp.empty() && expandedGroup >= 0)
                        closeCategory();
                    updateSearch();
                    computeMetrics();
                    markDirty();
                }
                if (l & GCS_RESULTSTR) {
                    LONG bytes = ImmGetCompositionStringW(imc, GCS_RESULTSTR, nullptr, 0);
                    wstring committed;
                    if (bytes > 0) {
                        committed.resize(size_t(bytes) / sizeof(wchar_t));
                        ImmGetCompositionStringW(imc, GCS_RESULTSTR, committed.data(), DWORD(bytes));
                    }
                    imeComp.clear();
                    if (!committed.empty())
                        insertText(committed);
                    ImmReleaseContext(h, imc);
                    return 0; // Suppress duplicate WM_CHAR for committed IME result
                }
                ImmReleaseContext(h, imc);
            }
            return 0;
        }
        case WM_IME_ENDCOMPOSITION:
            if (!imeComp.empty()) {
                imeComp.clear();
                updateSearch();
                computeMetrics();
                markDirty();
            }
            return 0;
        case WM_SETCURSOR: {
            if (LOWORD(l) == HTCLIENT) {
                bool hand = hoverHit.kind != HoverKind::None || hoverHit.onCardBody;
                bool ibeam = hoverHit.onSearchBox && hoverHit.kind != HoverKind::ClearBtn;
                SetCursor(LoadCursorW(nullptr, ibeam ? IDC_IBEAM : (hand ? IDC_HAND : IDC_ARROW)));
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            dismiss();
            return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE)
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        return self ? self->handleMessage(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }

    // ========================================================================
    integration::Icon entryIcon(bool isDark, bool squircle, const vector<integration::Icon>& dockIcons) {
        if (!wic)
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));

        EntryIconKey key{};
        key.dark = isDark;
        key.squircle = squircle;
        std::set<wstring> seenPaths;

        auto tryAdd = [&](HICON hicon, const wstring& path) {
            if (!hicon || key.count >= 7)
                return;
            for (int i = 0; i < key.count; ++i)
                if (key.icons[i] == hicon)
                    return;
            wstring lp = toLowerCopy(path);
            if (!lp.empty() && !seenPaths.insert(lp).second)
                return;
            key.icons[key.count++] = hicon;
        };

        // Priority 1: Diverse real apps round-robin across App Library categories (when catalog is loaded)
        if (!groups.empty()) {
            size_t maxLen = 0;
            for (const auto& g : groups)
                maxLen = std::max(maxLen, g.appIndices.size());
            for (size_t rank = 0; rank < maxLen && key.count < 7; ++rank) {
                for (const auto& g : groups) {
                    if (rank < g.appIndices.size()) {
                        int idx = g.appIndices[rank];
                        if (idx >= 0 && idx < int(apps.size()) && apps[idx].icon && apps[idx].icon->image)
                            tryAdd(apps[idx].icon->image, apps[idx].pin.path);
                    }
                    if (key.count >= 7)
                        break;
                }
            }
        }

        // Priority 2: Real pinned/running app icons from the Dock (available immediately on startup)
        for (const auto& icon : dockIcons) {
            if (key.count >= 7)
                break;
            if (isFolderOrSpecialDockIcon(icon))
                continue;
            tryAdd(icon->image, icon->path);
        }

        if (entryIconCache && entryIconCache->image && key == entryIconKey)
            return entryIconCache;

        auto rendered = renderGlassEntryIcon(wic.Get(), isDark, squircle, key.icons, key.count);
        if (rendered && rendered->image) {
            entryIconKey = key;
            entryIconCache = rendered;
        }
        return entryIconCache;
    }

    // Offscreen Snapshot Render Helper (for visual verification)
    // ========================================================================

    bool renderSnapshot(int w, int h, float scaleDpi, bool isDark, const vector<AppEntry>& sampleApps,
                        const wstring& q, int expandedIdx, const fs::path& outPngPath) {
        dpi = std::max(1.f, scaleDpi);
        dark = isDark;
        squircleIcons = true;
        if (!ensureTargets(w, h, false))
            return false;

        // Synthesize a rich scenic wallpaper gradient + colorful bokeh orbs for Kawase blur verification
        vector<BYTE> wall(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            float fy = float(y) / float(std::max(1, h - 1));
            for (int x = 0; x < w; ++x) {
                float fx = float(x) / float(std::max(1, w - 1));
                float r = isDark ? std::lerp(28.f, 78.f, fx * .7f + fy * .3f)
                                 : std::lerp(148.f, 224.f, fx * .5f + fy * .5f);
                float g = isDark ? std::lerp(42.f, 118.f, (1.f - fx) * .5f + fy * .5f)
                                 : std::lerp(186.f, 236.f, (1.f - fx) * .4f + fy * .6f);
                float b = isDark ? std::lerp(96.f, 168.f, fy)
                                 : std::lerp(245.f, 212.f, fy);
                auto orb = [&](float ox, float oy, float rad, float cr, float cg, float cb, float str) {
                    float d = std::hypot(fx - ox, (fy - oy) * float(h) / float(w)) / rad;
                    float wgt = std::exp(-2.2f * d * d) * str;
                    r = std::lerp(r, cr, wgt);
                    g = std::lerp(g, cg, wgt);
                    b = std::lerp(b, cb, wgt);
                };
                orb(0.22f, 0.28f, 0.24f, 92.f, 156.f, 255.f, 0.55f);
                orb(0.76f, 0.34f, 0.28f, 228.f, 112.f, 198.f, 0.45f);
                orb(0.55f, 0.78f, 0.30f, 74.f, 214.f, 186.f, 0.40f);
                size_t i = (size_t(y) * w + x) * 4;
                wall[i + 0] = BYTE(std::clamp(b, 0.f, 255.f));
                wall[i + 1] = BYTE(std::clamp(g, 0.f, 255.f));
                wall[i + 2] = BYTE(std::clamp(r, 0.f, 255.f));
                wall[i + 3] = 255;
            }
        }
        ctx->UpdateSubresource(screenTex.Get(), 0, nullptr, wall.data(), UINT(w * 4), 0);
        buildBlurredBackdrop();

        apps = sampleApps;
        catalogLoaded = true;
        loading = false;
        query = q;
        imeComp.clear();
        caret = query.size();
        expandedGroup = -1;
        lastExpandedGroup = -1;
        rebuildGroups();

        openSpring = {1.f, 0.f};
        cardSprings.assign(groups.size(), Motion{1.f, 0.f});
        searchSpring = {query.empty() ? 0.f : 1.f, 0.f};
        if (expandedIdx >= 0 && expandedIdx < int(groups.size())) {
            expandedGroup = expandedIdx;
            lastExpandedGroup = expandedIdx;
            expandedOriginRect = mainCardRect(expandedIdx);
            modalSpring = {1.f, 0.f};
            computeMetrics();
        } else {
            modalSpring = {0.f, 0.f};
        }

        RT outRT;
        if (!createRT(outRT, w, h))
            return false;
        renderToTarget(outRT.rtv.Get());

        // Readback & save PNG via WIC
        D3D11_TEXTURE2D_DESC sd{};
        sd.Width = UINT(w);
        sd.Height = UINT(h);
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(dev->CreateTexture2D(&sd, nullptr, &staging)))
            return false;
        ctx->CopyResource(staging.Get(), outRT.tex.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)))
            return false;

        vector<BYTE> bgra(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y)
            std::memcpy(&bgra[size_t(y) * w * 4], static_cast<const BYTE*>(map.pData) + size_t(y) * map.RowPitch,
                        size_t(w) * 4);
        ctx->Unmap(staging.Get(), 0);

        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> enc;
        ComPtr<IWICBitmapFrameEncode> frame;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        bool ok = wic && SUCCEEDED(wic->CreateStream(&stream)) &&
                  SUCCEEDED(stream->InitializeFromFilename(outPngPath.c_str(), GENERIC_WRITE)) &&
                  SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
                  SUCCEEDED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
                  SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
                  SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(UINT(w), UINT(h))) &&
                  SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
                  SUCCEEDED(frame->WritePixels(UINT(h), UINT(w * 4), UINT(bgra.size()), bgra.data())) &&
                  SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
        return ok;
    }
};

// ============================================================================
// Public AppLibrary forwarding methods
// ============================================================================

AppLibrary::AppLibrary() : impl(std::make_unique<Impl>()) {}
AppLibrary::~AppLibrary() = default;

integration::Icon AppLibrary::entryIcon(bool dark, bool squircleIcons,
                                        const vector<integration::Icon>& dockIcons) {
    return impl->entryIcon(dark, squircleIcons, dockIcons);
}

bool AppLibrary::toggle(HMONITOR monitor, HWND ownerDock, bool dark, bool animate, const DockVisual& visual,
                        int hz, float dpi, Callbacks callbacks) {
    if (impl->visible && !impl->dismissing) {
        impl->dismiss();
        return false;
    }
    return impl->open(monitor, ownerDock, dark, animate, visual, hz, dpi, std::move(callbacks));
}

void AppLibrary::dismiss() { impl->dismiss(); }
void AppLibrary::close() { impl->finishHide(); }
bool AppLibrary::shown() const { return impl->visible; }
bool AppLibrary::active() const { return impl->visible && !impl->dismissing; }

void AppLibrary::setDark(bool dark) {
    if (impl->dark != dark) {
        impl->dark = dark;
        impl->markDirty();
    }
}

double AppLibrary::advance(double now) { return impl->advance(now); }

bool AppLibrary::renderSnapshot(int width, int height, float dpi, bool dark,
                                const vector<AppEntry>& sampleApps, const wstring& query,
                                int expandedCategoryIndex, const fs::path& outPngPath) {
    return impl->renderSnapshot(width, height, dpi, dark, sampleApps, query, expandedCategoryIndex,
                                outPngPath);
}
