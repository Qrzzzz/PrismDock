// Native build tool. The application never needs to load a shader compiler.
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 1;
    std::ifstream input{std::filesystem::path(argv[1]),std::ios::binary};
    if(!input)return 1;
    std::string code{std::istreambuf_iterator<char>(input),{}};
    std::ofstream out{std::filesystem::path(argv[2]),std::ios::binary};
    std::string sourceName=std::filesystem::path(argv[1]).filename().string();
    std::vector<std::string> entries;
    if(argc==3){
        entries={"vs","ps","convertPS","iconVS","iconPS"};
    }else{
        for(int i=3;i<argc;++i){
            int len=WideCharToMultiByte(CP_UTF8,0,argv[i],-1,nullptr,0,nullptr,nullptr);
            std::string entry(len>0?len-1:0,'\0');
            if(len>1)WideCharToMultiByte(CP_UTF8,0,argv[i],-1,entry.data(),len,nullptr,nullptr);
            entries.push_back(std::move(entry));
        }
    }
    for(const std::string& entry:entries){
        Microsoft::WRL::ComPtr<ID3DBlob> blob,error;
        bool vertex=entry=="vs"||(entry.size()>=2&&entry.compare(entry.size()-2,2,"VS")==0);
        auto hr=D3DCompile(code.data(),code.size(),sourceName.c_str(),nullptr,nullptr,entry.c_str(),
                           vertex?"vs_4_0":"ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error);
        if(error)std::cerr<<static_cast<const char*>(error->GetBufferPointer());
        if(FAILED(hr))return 2;
        out<<"inline constexpr unsigned char "<<entry<<"Bytes[]={\n";
        auto bytes=static_cast<unsigned char*>(blob->GetBufferPointer());
        for(size_t i=0;i<blob->GetBufferSize();i++){
            out<<unsigned(bytes[i])<<',';
            if(i%32==31)out<<'\n';
        }
        out<<"};\n";
    }
    return out.good()?0:3;
}
