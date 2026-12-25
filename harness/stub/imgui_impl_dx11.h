#pragma once
#include <d3d11.h>
bool ImGui_ImplDX11_Init(ID3D11Device* device, ID3D11DeviceContext* ctx);
void ImGui_ImplDX11_Shutdown();
void ImGui_ImplDX11_NewFrame();
void ImGui_ImplDX11_RenderDrawData(void* draw_data);
