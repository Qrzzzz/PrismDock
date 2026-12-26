// Native build tool. The application never needs to load a shader compiler.
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <array>
int wmain(int argc,wchar_t** argv){
    if(argc!=3)return 1;
    std::ifstream input{std::filesystem::path(argv[1]),std::ios::binary};
    if(!input)return 1;
    std::string code{std::istreambuf_iterator<char>(input),{}};
    std::ofstream out{std::filesystem::path(argv[2]),std::ios::binary};
    for(const std::string entry:{"vs","ps","convertPS","iconVS","iconPS"}){
        Microsoft::WRL::ComPtr<ID3DBlob> blob,error;
        bool vertex=entry=="vs"||entry=="iconVS";
        auto hr=D3DCompile(code.data(),code.size(),"glass.hlsl",nullptr,nullptr,entry.c_str(),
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
