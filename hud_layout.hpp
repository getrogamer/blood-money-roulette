#pragma once
#include <windows.h>
#include <d3dx9core.h>
#include <algorithm>
#include <string>

namespace RouletteHud {
// d3dx9_27 rejects DT_NOPREFIX (even in measurement calls). Keep the
// rendering flags limited to those verified against the game's DLL.
inline constexpr DWORD TextFlags=DT_LEFT|DT_WORDBREAK;
inline int LineWidth(ID3DXFont* font,const std::string& text,int maximum) {
    if(text.empty())return 0;
    SIZE extent{};
    if(GetTextExtentPoint32A(font->GetDC(),text.c_str(),(int)text.size(),&extent) && extent.cx>0)
        return (int)extent.cx;
    RECT rectangle{0,0,maximum,32};
    const int height=font->DrawTextA(nullptr,text.c_str(),-1,&rectangle,
        DT_LEFT|DT_SINGLELINE|DT_CALCRECT,0xFFFFFFFF);
    if(height>0 && rectangle.right>rectangle.left)return (int)(rectangle.right-rectangle.left);
    // Failed measurements must not collapse the HUD to its minimum width.
    return std::min(540,maximum);
}
}
