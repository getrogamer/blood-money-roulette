#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <d3dx9core.h>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <vector>
#include <cstring>
#include "hud_layout.hpp"
#include "welcome.hpp"
using CreateFontFn=HRESULT(WINAPI*)(IDirect3DDevice9*,INT,UINT,UINT,UINT,BOOL,DWORD,DWORD,DWORD,DWORD,LPCSTR,ID3DXFont**);
int main(int argc,char** argv) {
    const bool welcome = argc > 1 && std::strcmp(argv[1], "welcome") == 0;
    const int folderIndex = welcome ? 2 : 1;
    const auto gameFolder = argc > folderIndex
        ? std::filesystem::absolute(argv[folderIndex]) : std::filesystem::current_path();
    const auto fontLibrary = gameFolder / "d3dx9_27.dll";
    auto dll = LoadLibraryW(fontLibrary.c_str());
    if (!dll) {
        std::fprintf(stderr, "Pass the Blood Money installation folder containing d3dx9_27.dll.\n");
        return 2;
    }
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=instance;wc.lpszClassName=L"RouletteRenderCheck";
    RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPED,0,0,900,480,nullptr,nullptr,instance,nullptr);
    auto api=Direct3DCreate9(D3D_SDK_VERSION);
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;
    pp.BackBufferWidth=900;pp.BackBufferHeight=480;pp.BackBufferFormat=D3DFMT_X8R8G8B8;
    IDirect3DDevice9* dev=nullptr;
    if(!api || FAILED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&dev)))return 1;
    auto raw=GetProcAddress(dll,"D3DXCreateFontA");CreateFontFn create=nullptr;std::memcpy(&create,&raw,sizeof(create));
    ID3DXFont* font=nullptr;
    if(!create || FAILED(create(dev,18,0,FW_SEMIBOLD,1,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI",&font)))return 2;
    const char* sample="[OK] Manuel Delgado: SAF SMG / Guard";
    dev->Clear(0,nullptr,D3DCLEAR_TARGET,0xFF202830,1,0);dev->BeginScene();
    const DWORD flags[]{DT_LEFT|DT_WORDBREAK,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX,
                        DT_LEFT|DT_SINGLELINE,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX};
    int good=0,bad=0;
    for(unsigned i=0;i<4;++i){
        RECT measure{0,0,800,100};
        int height=font->DrawTextA(nullptr,sample,-1,&measure,flags[i]|DT_CALCRECT,0xFFFFFFFF);
        RECT line{10,10+(int)i*45,850,50+(int)i*45};
        int drawn=font->DrawTextA(nullptr,sample,-1,&line,flags[i],0xFFFFFFFF);
        std::printf("flags=%08lX measure=%ldx%ld height=%d drawn=%d\n",flags[i],measure.right-measure.left,measure.bottom-measure.top,height,drawn);
        if(i==0)good=drawn;
        if(i==1)bad=drawn;
    }
    SIZE extent{};
    const BOOL measured=GetTextExtentPoint32A(font->GetDC(),sample,(int)std::strlen(sample),&extent);
    std::printf("GDI extent: success=%d width=%ld height=%ld\n",measured,extent.cx,extent.cy);
    std::vector<std::string> fixedLines{
        "ROULETTE 0.3.11 | ROGUELIKE", "A Vintage Year | Score 0 | Best 1",
        "Silent Assassin: POSSIBLE", sample, "Wearing: Guard", "Ctrl+F10 HUD | Reroll locked"};
    if(welcome){
        fixedLines.clear();
        for(const auto& line:RouletteWelcome::Lines)fixedLines.push_back(line.text);
        dev->Clear(0,nullptr,D3DCLEAR_TARGET,0xFF10151C,1,0);
    }
    int fixedWidth=0,fixedDraws=0;
    for(const auto& line:fixedLines)fixedWidth=std::max(fixedWidth,RouletteHud::LineWidth(font,line,880));
    fixedWidth=std::min(fixedWidth,welcome?698:880);
    int textY=welcome?16:220;
    for(unsigned i=0;i<fixedLines.size();++i){
        RECT measure{0,0,fixedWidth+2,0};
        const int height=std::max(19,font->DrawTextA(nullptr,fixedLines[i].c_str(),-1,&measure,RouletteHud::TextFlags|DT_CALCRECT,0xFFFFFFFF))+2;
        RECT box{10,textY,10+fixedWidth+2,textY+height};
        const DWORD color=welcome?RouletteWelcome::Lines[i].color:0xFFFFFFFF;
        if(font->DrawTextA(nullptr,fixedLines[i].c_str(),-1,&box,RouletteHud::TextFlags,color)>0)++fixedDraws;
        textY+=height;
    }
    const int shortWidth=RouletteHud::LineWidth(font,"Short",880);
    const int longWidth=RouletteHud::LineWidth(font,"Silent Assassin: AT RISK - Recover your suit before exiting",880);
    std::printf("Production flags: drawn=%d/%u width=%d short=%d long=%d\n",fixedDraws,(unsigned)fixedLines.size(),fixedWidth,shortWidth,longWidth);
    dev->EndScene();
    IDirect3DSurface9* rt=nullptr;IDirect3DSurface9* cpu=nullptr;
    dev->GetRenderTarget(0,&rt);dev->CreateOffscreenPlainSurface(900,480,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&cpu,nullptr);
    bool captured=false;unsigned textPixels=0;
    if(rt && cpu && SUCCEEDED(dev->GetRenderTargetData(rt,cpu))){
        D3DLOCKED_RECT pixels{};
        if(SUCCEEDED(cpu->LockRect(&pixels,nullptr,D3DLOCK_READONLY))){
            for(int y=welcome?0:220;y<(welcome?480:400);++y)for(int x=0;x<900;++x){
                const auto color=*(const DWORD*)((const char*)pixels.pBits+y*pixels.Pitch+x*4);
                if((color&0xFFFFFF)!=(welcome?0x10151Cu:0x202830u))++textPixels;
            }
            BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};
            file.bfType=0x4D42;file.bfOffBits=sizeof(file)+sizeof(info);file.bfSize=file.bfOffBits+900*480*4;
            info.biSize=sizeof(info);info.biWidth=900;info.biHeight=-480;info.biPlanes=1;info.biBitCount=32;
            std::ofstream output(welcome?"welcome-render-check.bmp":"hud-render-check.bmp",std::ios::binary);
            output.write((char*)&file,sizeof(file));output.write((char*)&info,sizeof(info));
            for(int y=0;y<480;++y)output.write((char*)pixels.pBits+y*pixels.Pitch,900*4);
            captured=bool(output);cpu->UnlockRect();
        }
    }
    if(cpu)cpu->Release();
    if(rt)rt->Release();
    font->Release();dev->Release();api->Release();DestroyWindow(window);
    FreeLibrary(dll);
    std::printf("normalDraw=%d rejectedFlagDraw=%d capture=%d productionTextPixels=%u\n",good,bad,captured,textPixels);
    return good>0 && measured && extent.cx>0 && captured && textPixels>100 &&
        fixedDraws==(int)fixedLines.size() && textY<=480 && longWidth>shortWidth && shortWidth>0?0:3;
}
