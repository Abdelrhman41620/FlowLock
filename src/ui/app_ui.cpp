#include "ui/app_ui.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winreg.h>
#include <algorithm>
#include <vector>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <atomic>
#include <mutex>
#include <thread>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "ui/arabic.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/voicefix.h"
#include "ui/flags.h"
#include "core/vpn.h"
#include "core/relays.h"
#include "core/vpngate.h"
#include "util.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
UiRuntime* g_ui = nullptr;
const wchar_t* kUiClass = L"FlowLockUiWindow";


LRESULT CALLBACK UiProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return true;
  switch (m) {
    case WM_SIZE:
      if (g_ui) {
        g_ui->setMinimized(w == SIZE_MINIMIZED);
        if (w != SIZE_MINIMIZED) g_ui->onResize(LOWORD(l), HIWORD(l));
      }
      return 0;
    case WM_SYSCOMMAND:
      if ((w & 0xfff0) == SC_KEYMENU) return 0;
      break;
    case WM_CLOSE:
      if (g_ui) g_ui->requestClose();
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

template <typename T> void Rel(void*& p) {
  if (p) { ((T*)p)->Release(); p = nullptr; }
}

std::string Rate(double bps) {
  char b[48];
  if (bps < 1024) std::snprintf(b, sizeof b, "%.0f B/s", bps);
  else if (bps < 1024 * 1024) std::snprintf(b, sizeof b, "%.1f KB/s", bps / 1024);
  else std::snprintf(b, sizeof b, "%.2f MB/s", bps / 1024 / 1024);
  return b;
}

bool Toggle(const char* id, bool* v, const Theme& t) {
  const float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.85f;
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - h) * 0.5f);
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(w, h));
  bool changed = false;
  if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }
  ImGuiStorage* st = ImGui::GetStateStorage();
  ImGuiID gid = ImGui::GetItemID();
  float target = *v ? 1.f : 0.f;
  float a = st->GetFloat(gid, target);
  a += (target - a) * 0.28f;
  if (std::fabs(target - a) < 0.01f) a = target;
  st->SetFloat(gid, a);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImVec4 off = ImGui::IsItemHovered() ? Mix(t.cardHi, t.dim, 0.35f) : Mix(t.cardHi, t.dim, 0.22f);
  ImVec4 bg = Mix(off, t.accent, a);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(bg), h * 0.5f);
  float cx = p.x + h * 0.5f + a * (w - h);
  // A bright thumb on an OFF toggle reads as ON: gray when off, light when on.
  ImVec4 thumb = Mix(ImVec4(0.55f, 0.58f, 0.56f, 1.0f), ImVec4(0.94f, 0.96f, 0.94f, 1.0f), a);
  dl->AddCircleFilled(ImVec2(cx, p.y + h * 0.5f), h * 0.38f, ImGui::ColorConvertFloat4ToU32(thumb));
  return changed;
}

void Pill(const char* text, const ImVec4& col, const ImVec4& txt) {
  ImVec2 ts = ImGui::CalcTextSize(text);
  ImVec2 pad(14, 7);
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float s = ImGui::GetFontSize() / 17.f;
  ImVec2 sz(ts.x + pad.x * 2 * s, ts.y + pad.y * 2 * s);
  dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(col), sz.y * 0.5f);
  dl->AddText(ImVec2(p.x + pad.x * s, p.y + pad.y * s), ImGui::ColorConvertFloat4ToU32(txt), text);
  ImGui::Dummy(sz);
}

void SpeedCell(double bps, double scaleMax, const Theme& t) {
  std::string s = Rate(bps);
  ImVec2 p = ImGui::GetCursorScreenPos();
  float w = ImGui::GetContentRegionAvail().x;
  float frac = (float)std::min(1.0, std::log10(1.0 + bps / 1024.0) / std::log10(1.0 + scaleMax / 1024.0));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float bh = 5.f * ImGui::GetFontSize() / 17.f;
  // Text sits at the top of the cell; the live bar goes clearly below it
  // (a 2px gap read as the bar touching the numbers).
  float gap = 6.f * ImGui::GetFontSize() / 17.f;
  float y = p.y + ImGui::GetTextLineHeight() + gap;
  dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + w, y + bh), ImGui::ColorConvertFloat4ToU32(t.cardHi), bh);
  if (frac > 0.005f)
    dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + std::max(bh, w * frac), y + bh),
                      ImGui::ColorConvertFloat4ToU32(Mix(t.accent, t.accent2, frac)), bh);
  ImGui::TextUnformatted(s.c_str());
  // Reserve exactly what the bar uses: gap + bar height + margin (2).
  ImGui::Dummy(ImVec2(0, gap + bh + 2));
}
}  // namespace

void SetAutostart(bool on) {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd;
  if (on)
    cmd = L"schtasks.exe /Create /TN \"FlowLock\" /TR \"\\\"" + std::wstring(exe) +
          L"\\\" --tray\" /SC ONLOGON /RL HIGHEST /F";
  else
    cmd = L"schtasks.exe /Delete /TN \"FlowLock\" /F";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(0);
  if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
}

bool UiRuntime::createDevice() {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd_;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  D3D_FEATURE_LEVEL fl;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  IDXGISwapChain* sc = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                             D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
  if (FAILED(hr))
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                       &sd, &sc, &dev, &fl, &ctx);
  if (FAILED(hr)) return false;
  sc_ = sc;
  dev_ = dev;
  ctx_ = ctx;
  createRtv();
  return true;
}

void UiRuntime::createRtv() {
  Rel<ID3D11RenderTargetView>(rtv_);
  ID3D11Texture2D* back = nullptr;
  ((IDXGISwapChain*)sc_)->GetBuffer(0, IID_PPV_ARGS(&back));
  ID3D11RenderTargetView* rtv = nullptr;
  ((ID3D11Device*)dev_)->CreateRenderTargetView(back, nullptr, &rtv);
  back->Release();
  rtv_ = rtv;
}

void UiRuntime::onResize(UINT w, UINT h) {
  pendW_ = w;
  pendH_ = h;
}

bool UiRuntime::create(HINSTANCE inst, AppState* st) {
  inst_ = inst;
  st_ = st;
  g_ui = this;
  closeRequested_ = false;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = UiProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
  wc.lpszClassName = kUiClass;
  RegisterClassExW(&wc);
  UINT dpi = GetDpiForSystem();
  scale_ = dpi / 96.0f;
  int w = (int)(1040 * scale_), h = (int)(680 * scale_);
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  int x = wa.left + ((wa.right - wa.left) - w) / 2, y = wa.top + ((wa.bottom - wa.top) - h) / 2;
  hwnd_ = CreateWindowExW(0, kUiClass, L"FlowLock", WS_OVERLAPPEDWINDOW, x, y, w, h, nullptr, nullptr, inst,
                          nullptr);
  if (!hwnd_) return false;
  if (!createDevice()) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    return false;
  }
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  const float fs = 17.0f * scale_;
  static const ImWchar arRanges[] = {0x0600, 0x06FF, 0xFB50, 0xFDFF, 0xFE70, 0xFEFF, 0};
  ImFont* base = nullptr;
  if (GetFileAttributesW(L"C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES)
    base = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", fs, nullptr,
                                        io.Fonts->GetGlyphRangesDefault());
  if (!base) base = io.Fonts->AddFontDefault();
  ImFontConfig mc;
  mc.MergeMode = true;
  if (GetFileAttributesW(L"C:\\Windows\\Fonts\\tahoma.ttf") != INVALID_FILE_ATTRIBUTES)
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\tahoma.ttf", fs, &mc, arRanges);
  else if (GetFileAttributesW(L"C:\\Windows\\Fonts\\arial.ttf") != INVALID_FILE_ATTRIBUTES)
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arial.ttf", fs, &mc, arRanges);
  ImGui_ImplWin32_Init(hwnd_);
  ImGui_ImplDX11_Init((ID3D11Device*)dev_, (ID3D11DeviceContext*)ctx_);
  appliedTheme_ = -1;
  tab_ = st->startTab;
  if (st->demoDoctor > 0) doctor_.demo(st->demoDoctor);
  else if (st->autoDoctor > 0) doctor_.start(st->autoDoctor);
  ShowWindow(hwnd_, SW_SHOWNORMAL);
  UpdateWindow(hwnd_);
  SetForegroundWindow(hwnd_);
  return true;
}

void UiRuntime::destroy() {
  if (!hwnd_) return;
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  Rel<ID3D11RenderTargetView>(rtv_);
  Rel<IDXGISwapChain>(sc_);
  Rel<ID3D11DeviceContext>(ctx_);
  Rel<ID3D11Device>(dev_);
  DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  g_ui = nullptr;
  rows_.clear();
  rows_.shrink_to_fit();
}

void UiRuntime::focus() {
  if (!hwnd_) return;
  if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
  SetForegroundWindow(hwnd_);
}

void UiRuntime::frame() {
  if (!hwnd_) return;
  if (minimized_) { Sleep(80); return; }
  if (pendW_ && pendH_) {
    Rel<ID3D11RenderTargetView>(rtv_);
    ((IDXGISwapChain*)sc_)->ResizeBuffers(0, pendW_, pendH_, DXGI_FORMAT_UNKNOWN, 0);
    createRtv();
    pendW_ = pendH_ = 0;
  }
  int theme;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    theme = st_->cfg->theme;
  }
  if (theme != appliedTheme_) {
    ApplyTheme(theme, scale_);
    appliedTheme_ = theme;
    BOOL dark = (theme != 1) ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
  }
  ImGui_ImplDX11_NewFrame();
  ImGui_ImplWin32_NewFrame();
  ImGui::NewFrame();
  draw();
  ImGui::Render();
  const Theme& t = GetTheme(theme);
  const float clear[4] = {t.bg.x, t.bg.y, t.bg.z, 1.f};
  ID3D11RenderTargetView* rtv = (ID3D11RenderTargetView*)rtv_;
  ID3D11DeviceContext* ctx = (ID3D11DeviceContext*)ctx_;
  ctx->OMSetRenderTargets(1, &rtv, nullptr);
  ctx->ClearRenderTargetView(rtv, clear);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  ((IDXGISwapChain*)sc_)->Present(1, 0);
}

void UiRuntime::draw() {
  double now = ImGui::GetTime();
  if (now - lastRows_ > 0.25) {
    // Stable row order: rows keep their first-seen positions, apps that just
    // appeared append at the bottom, and apps that left drop out without
    // moving the rest. A raw snapshot comes from unordered maps, so taking it
    // as-is made the list re-sort and jump under the user's cursor.
    auto snap = st_->eng->snapshot();
    std::vector<ProcRow> merged;
    merged.reserve(rows_.size() + snap.size());
    for (const auto& old : rows_) {
      auto it = std::find_if(snap.begin(), snap.end(),
                             [&](const ProcRow& r) { return r.name == old.name; });
      if (it != snap.end()) {
        merged.push_back(*it);
        snap.erase(it);
      }
    }
    for (const auto& r : snap) merged.push_back(r);
    rows_ = std::move(merged);
    lastRows_ = now;
  }
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->Pos);
  ImGui::SetNextWindowSize(vp->Size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
  ImGui::Begin("##root", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImGui::PopStyleVar();
  drawHeader();
  ImGui::BeginChild("##content", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
  // Order the user dictated: apps, game mode, Ping Guard, Doctor, Voice Fix,
  // VPN, Settings, Features, About. Apps stays leftmost in both languages.
  switch (tab_) {
    case 0: drawApps(); break;
    case 1: drawGame(); break;
    case 2: drawPing(); break;
    case 3: drawDoctor(); break;
    case 4: drawVoiceFix(); break;
    case 5: drawVpn(); break;
    case 6: drawSettings(); break;
    case 7: drawFeatures(); break;
    case 8: drawAbout(); break;
    default: drawApps(); break;
  }
  // Bottom padding: the last element must never sit clipped at the panel edge.
  ImGui::Dummy(ImVec2(0, 24 * scale_));
  ImGui::EndChild();
  ImGui::End();
}

void UiRuntime::drawHeader() {
  int lang;
  int theme;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    lang = st_->cfg->lang;
    theme = st_->cfg->theme;
  }
  const Theme& t = GetTheme(theme);
  ImGui::AlignTextToFramePadding();
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::SetWindowFontScale(1.45f);
  ImGui::TextUnformatted("FlowLock");
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PopStyleColor();
  ImGui::SameLine(0, 24 * scale_);
  // status pill
  const char* msg;
  ImVec4 col = Mix(t.card, t.good, 0.25f);
  if (st_->driverOff) { msg = Tr("drv_off", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else if (st_->lightMode && st_->engineOk) { msg = Tr("light_on", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else if (!st_->engineOk) { msg = Tr("engine_off", lang); col = Mix(t.card, t.danger, 0.35f); }
  else if (st_->eng->panic()) { msg = Tr("panic_on", lang); col = Mix(t.card, t.danger, 0.35f); }
  else if (st_->eng->engaged()) { msg = Tr("game_on", lang); col = Mix(t.card, t.good, 0.35f); }
  else if (!st_->eng->detectedGame().empty()) { msg = Tr("game_detected", lang); col = Mix(t.card, t.accent, 0.3f); }
  else if (st_->eng->pingGuardActive()) { msg = Tr("ping_on", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else msg = Tr("protected", lang);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2);
  Pill(msg, col, t.text);
  // right side: totals as small counter pills, down in sage, up in accent2
  char db[48], ub[48];
  std::snprintf(db, sizeof db, "%s  %s", Tr("down", lang), Rate(st_->eng->totalDownBps()).c_str());
  std::snprintf(ub, sizeof ub, "%s  %s", Tr("up", lang), Rate(st_->eng->totalUpBps()).c_str());
  float s = ImGui::GetFontSize() / 17.f;
  float pw = ImGui::CalcTextSize(db).x + 28 * s + ImGui::CalcTextSize(ub).x + 28 * s + 8;
  ImGui::SameLine(ImGui::GetWindowWidth() - pw - ImGui::GetStyle().WindowPadding.x);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2);
  Pill(db, Mix(t.card, t.accent, 0.22f), t.text);
  ImGui::SameLine(0, 8);
  Pill(ub, Mix(t.card, t.accent2, 0.22f), t.text);

  ImGui::Dummy(ImVec2(0, 4));
  const char* keys[9] = {"apps", "game", "ping", "doctor", "voicefix", "vpn", "settings", "features", "about"};
  // Nine tabs, one of them now long ("Voice Fix in Valorant"): measure the row
  // first and shrink the button padding until it fits, so no label is ever cut
  // off or pushed out of the window in either language.
  const float spacing = ImGui::GetStyle().ItemSpacing.x;
  float textSum = 0;
  for (int i = 0; i < 9; i++) textSum += ImGui::CalcTextSize(Tr(keys[i], lang)).x;
  const float avail = ImGui::GetWindowWidth() - 2 * ImGui::GetStyle().WindowPadding.x;
  float padX = 20 * scale_;
  const float needed = textSum + spacing * 8 + 2 * padX * 9;
  if (needed > avail) padX = (avail - textSum - spacing * 8) / 18.0f;
  if (padX < 7 * scale_) padX = 7 * scale_;
  for (int i = 0; i < 9; i++) {
    if (i) ImGui::SameLine();
    bool sel = tab_ == i;
    ImGui::PushStyleColor(ImGuiCol_Button, sel ? Mix(t.cardHi, t.accent, 0.35f) : t.card);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Mix(t.cardHi, t.accent, sel ? 0.45f : 0.2f));
    ImGui::PushStyleColor(ImGuiCol_Text, sel ? t.text : t.dim);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 22 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padX, 8 * scale_));
    std::string id = Lbl(keys[i], lang, keys[i]);
    if (ImGui::Button(id.c_str())) tab_ = i;
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
  }
  ImGui::Dummy(ImVec2(0, 2));
}

void UiRuntime::drawApps() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  bool showAll;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    showAll = cfg.showAll;
  }
  const Theme& t = GetTheme(theme);
  if (st_->lightMode && st_->engineOk) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s", Tr("light_note", lang));
    ImGui::PopStyleColor();
  } else if (st_->driverOff) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s", Tr("drv_off_note", lang));
    ImGui::PopStyleColor();
  } else if (!st_->engineOk) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    ImGui::TextWrapped("%s", Tr("eng_err", lang));
    ImGui::PopStyleColor();
    ImGui::TextWrapped("%s", st_->engineErr.c_str());
    return;
  }
  if (ImGui::Checkbox(Tr("show_all", lang), &showAll)) {
    std::lock_guard<std::mutex> lk(cfg.m);
    cfg.showAll = showAll;
    cfg.dirty = true;
  }
  if (rows_.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextUnformatted(Tr("no_data", lang));
    ImGui::PopStyleColor();
    return;
  }
  double mx = 100 * 1024;
  for (auto& r : rows_) mx = std::max(mx, std::max(r.downBps, r.upBps));
  ImGuiTableFlags fl = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                       ImGuiTableFlags_PadOuterX;
  if (!ImGui::BeginTable("apps", 7, fl)) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn(Tr("app", lang), ImGuiTableColumnFlags_WidthStretch, 2.2f);
  ImGui::TableSetupColumn(Tr("down", lang), ImGuiTableColumnFlags_WidthStretch, 1.5f);
  ImGui::TableSetupColumn(Tr("up", lang), ImGuiTableColumnFlags_WidthStretch, 1.5f);
  ImGui::TableSetupColumn(Tr("limit_down", lang), ImGuiTableColumnFlags_WidthStretch, 1.4f);
  ImGui::TableSetupColumn(Tr("limit_up", lang), ImGuiTableColumnFlags_WidthStretch, 1.4f);
  ImGui::TableSetupColumn(Tr("block", lang), ImGuiTableColumnFlags_WidthFixed, 80 * scale_);
  ImGui::TableSetupColumn(Tr("status", lang), ImGuiTableColumnFlags_WidthStretch, 1.1f);
  ImGui::TableHeadersRow();
  for (auto& r : rows_) {
    Rule rule;
    bool hasRule = false;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      auto it = cfg.rules.find(r.name);
      if (it != cfg.rules.end()) { rule = it->second; hasRule = true; }
    }
    bool essential = IsEssentialName(r.name);
    // Windows and security processes are hidden by default so the table shows
    // only the background apps worth limiting. Never hidden: the game,
    // Discord, and anything the user already limited or blocked.
    if (essential && !showAll && !r.isGame && r.name != "discord.exe" && !hasRule && !r.blocked && !r.throttled)
      continue;
    ImGui::PushID(r.name.c_str());
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, r.isGame ? t.accent : t.text);
    ImGui::TextUnformatted(r.name.c_str());
    ImGui::PopStyleColor();
    ImGui::TableNextColumn();
    SpeedCell(r.downBps, mx, t);
    ImGui::TableNextColumn();
    SpeedCell(r.upBps, mx, t);
    bool changed = false;
    if (essential) {
      // Essential rows are read-only even in Show all: blocking one of these
      // breaks Windows networking or the antivirus.
      ImGui::TableNextColumn();
      ImGui::TableNextColumn();
      ImGui::TableNextColumn();
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("-");
      ImGui::PopStyleColor();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::TextUnformatted(Tr("st_system", lang));
      ImGui::PopStyleColor();
      ImGui::PopID();
      continue;
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputInt("##d", &rule.downKB, 0, 0)) changed = true;
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputInt("##u", &rule.upKB, 0, 0)) changed = true;
    ImGui::TableNextColumn();
    if (Toggle("##b", &rule.block, t)) changed = true;
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    if (r.blocked) { ImGui::PushStyleColor(ImGuiCol_Text, t.danger); ImGui::TextUnformatted(Tr("st_blocked", lang)); ImGui::PopStyleColor(); }
    else if (r.throttled) { ImGui::PushStyleColor(ImGuiCol_Text, t.accent2); ImGui::TextUnformatted(Tr("st_throttled", lang)); ImGui::PopStyleColor(); }
    else if (r.isGame) { ImGui::PushStyleColor(ImGuiCol_Text, t.accent); ImGui::TextUnformatted(Tr("st_game", lang)); ImGui::PopStyleColor(); }
    else if (r.allowed && st_->eng->engaged()) { ImGui::PushStyleColor(ImGuiCol_Text, t.good); ImGui::TextUnformatted(Tr("st_allowed", lang)); ImGui::PopStyleColor(); }
    else { ImGui::PushStyleColor(ImGuiCol_Text, t.dim); ImGui::TextUnformatted(Tr("st_ok", lang)); ImGui::PopStyleColor(); }
    if (changed) {
      rule.downKB = std::clamp(rule.downKB, 0, 10000000);
      rule.upKB = std::clamp(rule.upKB, 0, 10000000);
      std::lock_guard<std::mutex> lk(cfg.m);
      cfg.rules[r.name] = rule;
      cfg.dirty = true;
    }
    ImGui::PopID();
  }
  ImGui::EndTable();
}

void UiRuntime::drawGame() {
  Config& cfg = *st_->cfg;
  std::unique_lock<std::mutex> lk(cfg.m);
  int lang = cfg.lang;
  const Theme& t = GetTheme(cfg.theme);
  bool gm = cfg.gameMode;
  bool strict = cfg.strictCut;
  bool ov = cfg.overlay;
  int bg = cfg.bgLimitKB;
  std::vector<std::string> games = cfg.games;
  std::vector<std::string> allow = cfg.allow;
  lk.unlock();
  bool changed = false;
  std::string det = st_->eng->detectedGame();
  bool engaged = st_->eng->engaged();

  ImGui::BeginChild("##gamescroll", ImVec2(0, 0));
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("game_toggle", lang));
  ImGui::SameLine(0, 16 * scale_);
  if (Toggle("##gm", &gm, t)) changed = true;
  ImGui::SameLine(0, 26 * scale_);
  if (engaged)
    Pill(Tr("gm_on", lang), Mix(t.card, t.good, 0.40f), t.text);
  else if (!det.empty())
    Pill(Tr("detected", lang), Mix(t.card, t.accent, 0.35f), t.text);
  else
    Pill(Tr("no_game", lang), t.cardHi, t.dim);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("game_hint", lang));
  ImGui::PopStyleColor();

  ImGui::Dummy(ImVec2(0, 6));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("detected", lang));
  ImGui::PopStyleColor();
  ImGui::SameLine();
  if (!det.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(det.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 18 * scale_);
    if (engaged) {
      if (ImGui::Button(Lbl("exit_gm", lang, "exitgm").c_str(), ImVec2(150 * scale_, 0))) st_->eng->disengage();
    } else if (ImGui::Button(Lbl("enter_gm", lang, "entergm").c_str(), ImVec2(210 * scale_, 0))) {
      st_->eng->engage(det);
    }
  } else {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(st_->eng->launcherRunning() ? Tr("launcher", lang) : Tr("no_game", lang));
  }
  if (engaged) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s %s", Tr("gm_only", lang), st_->eng->engagedGame().c_str());
    ImGui::PopStyleColor();
  }

  ImGui::Dummy(ImVec2(0, 8));
  ImGui::TextUnformatted(Tr("mode_title", lang));
  // Ring radios: a 1px frame around the circle, filled dot for the selected.
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1);
  if (ImGui::RadioButton(Lbl("mode_cut", lang, "mc").c_str(), strict)) { strict = true; changed = true; }
  if (ImGui::RadioButton(Lbl("mode_slow", lang, "ms").c_str(), !strict)) { strict = false; changed = true; }
  ImGui::PopStyleVar();
  if (!strict) {
    ImGui::SetNextItemWidth(320 * scale_);
    if (ImGui::SliderInt("##bg", &bg, 8, 1024, "%d KB/s")) changed = true;
  }
  ImGui::Dummy(ImVec2(0, 6));
  if (Toggle("##ov", &ov, t)) changed = true;
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("overlay_btn", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("overlay_hint", lang));
  ImGui::TextUnformatted(Tr("gm_hotkey", lang));
  ImGui::PopStyleColor();

  ImGui::Dummy(ImVec2(0, 8));
  ImGui::TextUnformatted(Tr("allow_list", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("allow_hint", lang));
  ImGui::PopStyleColor();
  ImGui::BeginChild("##allow", ImVec2(0, 110 * scale_), ImGuiChildFlags_Borders);
  int rmAllow = -1;
  for (size_t i = 0; i < allow.size(); i++) {
    ImGui::PushID((int)(1000 + i));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(allow[i].c_str());
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 90 * scale_);
    if (ImGui::SmallButton(Lbl("remove", lang, "rma").c_str())) rmAllow = (int)i;
    ImGui::PopID();
  }
  ImGui::EndChild();
  ImGui::SetNextItemWidth(240 * scale_);
  if (ImGui::BeginCombo("##runallow", Tr("add_running", lang))) {
    for (auto& r : rows_) {
      if (std::find(allow.begin(), allow.end(), r.name) != allow.end()) continue;
      if (ImGui::Selectable(r.name.c_str())) { allow.push_back(r.name); changed = true; }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(240 * scale_);
  ImGui::InputTextWithHint("##manallow", Tr("add_manual", lang), manualAllow_, sizeof manualAllow_);
  ImGui::SameLine();
  if (ImGui::Button(Lbl("add", lang, "addallow").c_str()) && manualAllow_[0]) {
    std::string n = Lower(manualAllow_);
    if (std::find(allow.begin(), allow.end(), n) == allow.end()) allow.push_back(n);
    manualAllow_[0] = 0;
    changed = true;
  }
  if (rmAllow >= 0) { allow.erase(allow.begin() + rmAllow); changed = true; }

  ImGui::Dummy(ImVec2(0, 8));
  ImGui::TextUnformatted(Tr("games_list", lang));
  ImGui::BeginChild("##games", ImVec2(0, 150 * scale_), ImGuiChildFlags_Borders);
  int removeIdx = -1;
  for (size_t i = 0; i < games.size(); i++) {
    ImGui::PushID((int)i);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(games[i].c_str());
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 90 * scale_);
    if (ImGui::SmallButton(Lbl("remove", lang, "rm").c_str())) removeIdx = (int)i;
    ImGui::PopID();
  }
  ImGui::EndChild();
  ImGui::SetNextItemWidth(240 * scale_);
  if (ImGui::BeginCombo("##running", Tr("add_running", lang))) {
    for (auto& r : rows_) {
      if (std::find(games.begin(), games.end(), r.name) != games.end()) continue;
      if (ImGui::Selectable(r.name.c_str())) { games.push_back(r.name); changed = true; }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(240 * scale_);
  ImGui::InputTextWithHint("##manual", Tr("add_manual", lang), manualGame_, sizeof manualGame_);
  ImGui::SameLine();
  if (ImGui::Button(Lbl("add", lang, "addbtn").c_str()) && manualGame_[0]) {
    std::string n = Lower(manualGame_);
    if (std::find(games.begin(), games.end(), n) == games.end()) games.push_back(n);
    manualGame_[0] = 0;
    changed = true;
  }
  if (removeIdx >= 0) { games.erase(games.begin() + removeIdx); changed = true; }
  ImGui::EndChild();

  if (changed) {
    lk.lock();
    cfg.gameMode = gm;
    cfg.strictCut = strict;
    cfg.overlay = ov;
    cfg.bgLimitKB = bg;
    cfg.games = games;
    cfg.allow = allow;
    cfg.dirty = true;
  }
}

void UiRuntime::drawPing() {
  Config& cfg = *st_->cfg;
  std::unique_lock<std::mutex> lk(cfg.m);
  int lang = cfg.lang;
  const Theme& t = GetTheme(cfg.theme);
  bool on = cfg.pingGuard;
  int th = cfg.pingThreshold;
  char target[96];
  std::snprintf(target, sizeof target, "%s", cfg.pingTarget.c_str());
  lk.unlock();
  bool changed = false;
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("ping_toggle", lang));
  ImGui::SameLine(0, 16 * scale_);
  if (Toggle("##pg", &on, t)) changed = true;
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("ping_hint", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 6));
  ImGui::TextUnformatted(Tr("ping_target", lang));
  ImGui::SetNextItemWidth(260 * scale_);
  if (ImGui::InputText("##pt", target, sizeof target)) changed = true;
  ImGui::TextUnformatted(Tr("ping_thresh", lang));
  ImGui::SetNextItemWidth(320 * scale_);
  if (ImGui::SliderInt("##th", &th, 5, 100, "+%d ms")) changed = true;
  ImGui::Dummy(ImVec2(0, 8));
  char buf[128];
  std::snprintf(buf, sizeof buf, "%s: %.0f ms     %s: %.0f ms", Tr("ping_now", 0), st_->eng->pingMs(),
                Tr("ping_base", 0), st_->eng->pingBaseline());
  ImGui::TextUnformatted(buf);
  // graph
  std::vector<float> h = st_->eng->pingHistory();
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImVec2 sz(ImGui::GetContentRegionAvail().x, std::max(120.f * scale_, ImGui::GetContentRegionAvail().y - 8));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(t.cardHi), 12 * scale_);
  float mx = 50;
  for (float v : h) mx = std::max(mx, v);
  mx *= 1.15f;
  float base = (float)st_->eng->pingBaseline();
  float ty = p.y + sz.y - (base + th) / mx * (sz.y - 20 * scale_) - 10 * scale_;
  dl->AddLine(ImVec2(p.x + 8, ty), ImVec2(p.x + sz.x - 8, ty), ImGui::ColorConvertFloat4ToU32(Mix(t.danger, t.cardHi, 0.4f)), 1.5f);
  if (h.size() > 1) {
    ImVec2 prev(0, 0);
    bool havePrev = false;
    for (size_t i = 0; i < h.size(); i++) {
      if (h[i] < 0) { havePrev = false; continue; }
      float x = p.x + 12 + (sz.x - 24) * ((float)i / 119.f);
      float y = p.y + sz.y - h[i] / mx * (sz.y - 20 * scale_) - 10 * scale_;
      if (havePrev) dl->AddLine(prev, ImVec2(x, y), ImGui::ColorConvertFloat4ToU32(t.accent), 2.5f * scale_);
      prev = ImVec2(x, y);
      havePrev = true;
    }
  }
  ImGui::Dummy(sz);
  if (changed) {
    lk.lock();
    cfg.pingGuard = on;
    cfg.pingThreshold = th;
    cfg.pingTarget = target;
    cfg.dirty = true;
  }
}

void UiRuntime::drawDoctor() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  bool pg;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    pg = cfg.pingGuard;
  }
  const Theme& t = GetTheme(theme);
  DoctorSnapshot s = doctor_.snapshot();
  const DoctorInput& in = s.in;
  bool hasData = s.running || s.done;

  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("doc_intro", lang));
  ImGui::PopStyleColor();
  if (s.demo) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.70f, 0.25f, 1.f));
    ImGui::TextUnformatted("DEMO DATA (screenshot test, not a real measurement)");
    ImGui::PopStyleColor();
  }
  ImGui::Dummy(ImVec2(0, 4));
  if (s.running) {
    if (ImGui::Button(Lbl("doc_stop", lang, "docstop").c_str())) doctor_.cancel();
    ImGui::SameLine();
    ImGui::ProgressBar(s.progress, ImVec2(260 * scale_, 0), "");
    ImGui::SameLine();
    ImGui::TextUnformatted(Tr("doc_running", lang));
  } else {
    if (ImGui::Button(Lbl(s.done ? "doc_again" : "doc_start", lang, "docgo").c_str())) doctor_.start(45);
  }
  ImGui::Dummy(ImVec2(0, 6));

  // ---- the path: PC - (Wi-Fi or cable) - router - provider line - internet ----
  const ImVec4 warn(0.93f, 0.70f, 0.25f, 1.f);
  auto lossy = [](const DoctorTarget& x) { return x.sent >= 20 && x.lossPct() >= 1.5; };
  auto silent = [](const DoctorTarget& x) { return x.sent >= 20 && x.lossPct() >= 90.0; };
  // 0 unknown, 1 good, 2 warn, 3 bad
  int segA = 0, segB = 0;
  char capA[48] = "", capB[48] = "";
  if (hasData && in.haveGateway && in.gw.sent >= 20) {
    segA = lossy(in.gw) ? 3 : (in.gw.jitter > 12 || in.gw.maxMs > 100 ? 2 : 1);
    std::snprintf(capA, sizeof capA, "%.1f%%  %.0f ms", in.gw.lossPct(), in.gw.avg);
  }
  if (hasData && in.net[0].sent >= 20 && in.net[1].sent >= 20) {
    bool a = lossy(in.net[0]) && !silent(in.net[0]), b = lossy(in.net[1]) && !silent(in.net[1]);
    if (silent(in.net[0]) && silent(in.net[1])) segB = 2;
    else if (a && b) segB = 3;
    else if (a || b) segB = 2;
    else segB = (in.net[0].jitter > 20 || in.net[1].jitter > 20) ? 2 : 1;
    double l = std::max(in.net[0].lossPct(), in.net[1].lossPct());
    double ms = (in.net[0].avg + in.net[1].avg) / 2;
    std::snprintf(capB, sizeof capB, "%.1f%%  %.0f ms", l, ms);
  }
  auto col = [&](int st) { return st == 1 ? t.good : st == 2 ? warn : st == 3 ? t.danger : t.dim; };
  {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float W = ImGui::GetContentRegionAvail().x;
    float H = 112 * scale_;
    dl->AddRectFilled(p, ImVec2(p.x + W, p.y + H), ImGui::ColorConvertFloat4ToU32(t.card), 14 * scale_);
    const int N = 4;
    float pad = 70 * scale_;
    float x[N];
    for (int i = 0; i < N; i++) {
      float f = (float)i / (N - 1);
      x[i] = p.x + pad + (W - 2 * pad) * (lang == 1 ? 1.f - f : f);
    }
    float cy = p.y + 38 * scale_;
    float r = 17 * scale_;
    // segments: 0-1 (PC to router), 1-2 and 2-3 (router, provider line, internet)
    int segs[3] = {segA, segB, segB};
    for (int i = 0; i < 3; i++)
      dl->AddLine(ImVec2(x[i], cy), ImVec2(x[i + 1], cy), ImGui::ColorConvertFloat4ToU32(col(segs[i])), 5 * scale_);
    const char* nameKeys[N] = {"doc_n_pc", "doc_n_router", "doc_n_isp", "doc_n_net"};
    int nodeSt[N] = {hasData ? 1 : 0, segA == 0 ? 0 : (segA == 3 ? 3 : 1), segB, segB};
    // The router node reflects the PC-router leg; the provider and internet nodes the outward leg.
    nodeSt[1] = segA;
    for (int i = 0; i < N; i++) {
      dl->AddCircleFilled(ImVec2(x[i], cy), r, ImGui::ColorConvertFloat4ToU32(t.cardHi));
      dl->AddCircle(ImVec2(x[i], cy), r, ImGui::ColorConvertFloat4ToU32(col(nodeSt[i])), 0, 3.5f * scale_);
      const char* nm = Tr(nameKeys[i], lang);
      float w = ImGui::CalcTextSize(nm).x;
      dl->AddText(ImVec2(x[i] - w / 2, cy + r + 6 * scale_), ImGui::ColorConvertFloat4ToU32(t.text), nm);
    }
    const char* linkName = Tr(in.wifi ? "doc_n_wifi" : "doc_n_cable", lang);
    float lw = ImGui::CalcTextSize(linkName).x;
    float mx = (x[0] + x[1]) / 2;
    dl->AddText(ImVec2(mx - lw / 2, cy - r - 18 * scale_), ImGui::ColorConvertFloat4ToU32(t.dim), hasData ? linkName : "");
    float ay = cy + r + 6 * scale_ + ImGui::GetTextLineHeight() + 4 * scale_;
    if (capA[0]) {
      float w = ImGui::CalcTextSize(capA).x;
      dl->AddText(ImVec2(mx - w / 2, cy - r - 2 * scale_ - 0), ImGui::ColorConvertFloat4ToU32(col(segA)), "");
      dl->AddText(ImVec2(x[1] - w / 2, ay), ImGui::ColorConvertFloat4ToU32(col(segA)), capA);
    }
    if (capB[0]) {
      float w = ImGui::CalcTextSize(capB).x;
      dl->AddText(ImVec2(x[3] - w / 2, ay), ImGui::ColorConvertFloat4ToU32(col(segB)), capB);
    }
    ImGui::Dummy(ImVec2(W, H));
  }
  ImGui::Dummy(ImVec2(0, 6));

  // ---- verdict card ----
  Verdict v = s.verdict;
  const char* vk = VerdictKey(v);
  ImVec4 vc = (v == Verdict::Healthy) ? t.good
              : (v == Verdict::LocalWifi || v == Verdict::LocalWired || v == Verdict::RouterOrIsp) ? t.danger
              : (v == Verdict::None || v == Verdict::TooShort) ? t.dim : warn;
  ImGui::PushStyleColor(ImGuiCol_ChildBg, Mix(t.card, vc, 0.16f));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14 * scale_);
  ImGui::BeginChild("##verdict", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
  std::string tk = std::string(vk) + "_t", dk = std::string(vk) + "_d";
  ImGui::PushStyleColor(ImGuiCol_Text, vc);
  ImGui::SetWindowFontScale(1.2f);
  ImGui::TextWrapped("%s", Tr(tk.c_str(), lang));
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PopStyleColor();
  ImGui::TextWrapped("%s", Tr(dk.c_str(), lang));
  if (s.done) {
    ImGui::Dummy(ImVec2(0, 4));
    const char* ctx = st_->driverOff || st_->lightMode || !st_->engineOk ? "doc_ctx_off"
                      : (pg || st_->eng->blockedApps() + st_->eng->throttledApps() > 0) ? "doc_ctx_on" : "doc_ctx_idle";
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s", Tr(ctx, lang));
    ImGui::PopStyleColor();
  }
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("doc_footer", lang));
  ImGui::PopStyleColor();
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 6));
  // ---- numbers ----
  if (hasData) {
    if (ImGui::BeginTable("##doctbl", 4, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 2.4f);
      ImGui::TableSetupColumn("b");
      ImGui::TableSetupColumn("c");
      ImGui::TableSetupColumn("d");
      const DoctorTarget* rows[3] = {&in.gw, &in.net[0], &in.net[1]};
      const char* rk[3] = {"doc_r_router", "doc_r_cf", "doc_r_g"};
      ImGui::TableNextRow();
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(Tr("doc_col_loss", lang));
      ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(Tr("doc_col_ping", lang));
      ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(Tr("doc_col_jit", lang));
      ImGui::PopStyleColor();
      for (int i = 0; i < 3; i++) {
        if (i == 0 && !in.haveGateway) continue;
        const DoctorTarget& x = *rows[i];
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(Tr(rk[i], lang));
        char b[40];
        ImGui::TableSetColumnIndex(1);
        bool bad = x.sent >= 20 && x.lossPct() >= 1.5;
        ImGui::PushStyleColor(ImGuiCol_Text, bad ? t.danger : t.text);
        std::snprintf(b, sizeof b, "%.1f%%  (%d/%d)", x.lossPct(), x.lost, x.sent);
        ImGui::TextUnformatted(b);
        ImGui::PopStyleColor();
        ImGui::TableSetColumnIndex(2); std::snprintf(b, sizeof b, "%.0f ms", x.avg); ImGui::TextUnformatted(b);
        ImGui::TableSetColumnIndex(3); std::snprintf(b, sizeof b, "%.0f ms", x.jitter); ImGui::TextUnformatted(b);
      }
      ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, 4));
  }

}

void UiRuntime::drawSettings() {
  Config& cfg = *st_->cfg;
  std::unique_lock<std::mutex> lk(cfg.m);
  int lang = cfg.lang;
  int theme = cfg.theme;
  bool auto_ = cfg.autostart;
  bool osd = cfg.osd;
  bool noDrv = cfg.noDriver;
  bool lightOn = cfg.lightMode;
  bool httpsOnly = cfg.vpnHttpsOnly;
  lk.unlock();
  const Theme& t = GetTheme(theme);
  bool changed = false;
  ImGui::TextUnformatted(Tr("theme", lang));
  ImGui::SetNextItemWidth(300 * scale_);
  if (ImGui::BeginCombo("##theme", GetTheme(theme).name)) {
    for (int i = 0; i < kThemeCount; i++)
      if (ImGui::Selectable(GetTheme(i).name, i == theme)) { theme = i; changed = true; }
    ImGui::EndCombo();
  }
  ImGui::Dummy(ImVec2(0, 6));
  ImGui::TextUnformatted(Tr("language", lang));
  if (ImGui::Button("English")) { lang = 0; changed = true; }
  ImGui::SameLine();
  std::string arLbl = std::string(Tr("language", 1)) + "###arbtn";
  std::string arName = ShapeArabicUtf8("العربية") + "###arbtn2";
  if (ImGui::Button(arName.c_str())) { lang = 1; changed = true; }
  ImGui::Dummy(ImVec2(0, 10));
  ImGui::AlignTextToFramePadding();
  if (Toggle("##as", &auto_, t)) { changed = true; SetAutostart(auto_); }
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("autostart", lang));
  if (Toggle("##osd", &osd, t)) changed = true;
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("osd", lang));
  if (Toggle("##light", &lightOn, t)) {
    changed = true;
    if (lightOn) noDrv = false;
  }
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("light", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("light_hint", lang));
  ImGui::PopStyleColor();
  if (Toggle("##nodrv", &noDrv, t)) {
    changed = true;
    if (noDrv) lightOn = false;
  }
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("nodrv", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("nodrv_hint", lang));
  ImGui::PopStyleColor();
  if (Toggle("##vpnhttps", &httpsOnly, t)) {
    changed = true;
    relays::SetHttpsOnly(httpsOnly);
  }
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("vpn_https", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("vpn_https_hint", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 10));
  bool panic = st_->eng->panic();
  if (Toggle("##panic", &panic, t)) st_->eng->setPanic(panic);
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("panic_btn", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextUnformatted(Tr("hotkey", lang));
  ImGui::Dummy(ImVec2(0, 6));
  ImGui::TextWrapped("%s", Tr("tray_hint", lang));
  ImGui::PopStyleColor();
  if (changed) {
    lk.lock();
    cfg.theme = theme;
    cfg.lang = lang;
    cfg.autostart = auto_;
    cfg.osd = osd;
    cfg.noDriver = noDrv;
    cfg.lightMode = lightOn;
    cfg.vpnHttpsOnly = httpsOnly;
    cfg.dirty = true;
  }
}

void UiRuntime::drawFeatures() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::SetWindowFontScale(1.3f);
  ImGui::TextWrapped("%s", Tr("feat_head", lang));
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PopStyleColor();
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("feat_sub", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 4));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, t.card);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12 * scale_);
  for (int i = 1; i <= 9; i++) {
    char tk[16], dk[16], id[16];
    std::snprintf(tk, sizeof tk, "feat_%d_t", i);
    std::snprintf(dk, sizeof dk, "feat_%d_d", i);
    std::snprintf(id, sizeof id, "##f%d", i);
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    // Feature titles in the theme accent: the blue accent2 reads off-theme.
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
    ImGui::TextUnformatted(Tr(tk, lang));
    ImGui::PopStyleColor();
    ImGui::TextWrapped("%s", Tr(dk, lang));
    ImGui::EndChild();
  }
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

void UiRuntime::drawAbout() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  ImGui::Dummy(ImVec2(0, 4));
  ImVec2 p = ImGui::GetCursorScreenPos();
  float s = 108 * scale_;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), IM_COL32(17, 17, 20, 255), 26 * scale_);
  ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
  dl->AddCircleFilled(c, s * 0.33f, IM_COL32(255, 140, 50, 255), 48);
  // A lightning bolt is a concave hexagon; AddConvexPolyFilled mis-renders
  // concave shapes (the "strange" logo). Draw it as two convex quads instead.
  ImVec2 bA{c.x + s * 0.05f, c.y - s * 0.24f}, bB{c.x - s * 0.15f, c.y + s * 0.03f},
         bC{c.x - s * 0.01f, c.y + s * 0.03f}, bD{c.x - s * 0.06f, c.y + s * 0.24f},
         bE{c.x + s * 0.15f, c.y - s * 0.05f}, bF{c.x + s * 0.01f, c.y - s * 0.05f};
  ImVec2 q1[4] = {bA, bB, bC, bF};
  ImVec2 q2[4] = {bC, bD, bE, bF};
  dl->AddConvexPolyFilled(q1, 4, IM_COL32(17, 17, 20, 255));
  dl->AddConvexPolyFilled(q2, 4, IM_COL32(17, 17, 20, 255));
  ImGui::Dummy(ImVec2(s, s));
  ImGui::SameLine(0, 24 * scale_);
  ImGui::BeginGroup();
  ImGui::SetWindowFontScale(1.6f);
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::TextUnformatted("FlowLock");
  ImGui::PopStyleColor();
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextUnformatted(Tr("about_by", lang));
  ImGui::TextUnformatted(Tr("about_tag", lang));
  char ver[64];
  std::snprintf(ver, sizeof ver, "%s %s (%s)", Tr("version", lang), FLOWLOCK_VERSION, FLOWLOCK_BUILD);
  ImGui::TextUnformatted(ver);
  ImGui::PopStyleColor();
  ImGui::EndGroup();
  ImGui::Dummy(ImVec2(0, 10));
  ImGui::TextWrapped("%s", Tr("about_desc", lang));
  ImGui::Dummy(ImVec2(0, 6));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("about_engine", lang));
  ImGui::TextWrapped("%s", Tr("about_license", lang));
  ImGui::TextWrapped("%s", Tr("about_keys", lang));
  ImGui::TextWrapped("%s", Tr("about_thanks", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 8));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextUnformatted(Tr("about_repo", lang));
  ImGui::PopStyleColor();
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::TextUnformatted("github.com/Abdelrhman41620/FlowLock");
  ImGui::PopStyleColor();
  ImGui::SameLine();
  if (ImGui::SmallButton("copy###copyrepo")) ImGui::SetClipboardText("https://github.com/Abdelrhman41620/FlowLock");
  ImGui::Dummy(ImVec2(0, 10));
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::TextUnformatted(Tr("support_title", lang));
  ImGui::PopStyleColor();
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("support_hint", lang));
  ImGui::PopStyleColor();
  if (ImGui::Button(Lbl("support_whatsapp", lang, "wa").c_str()))
    ShellExecuteW(hwnd_, L"open", L"https://wa.me/201013881428", nullptr, nullptr, SW_SHOWNORMAL);
  ImGui::SameLine();
  if (ImGui::Button(Lbl("support_email", lang, "em").c_str()))
    ShellExecuteW(hwnd_, L"open", L"mailto:vyron.tvn@gmail.com", nullptr, nullptr, SW_SHOWNORMAL);
}

void UiRuntime::drawVpn() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  relays::Tick();  // the 30-minute refresh of the country list
  vpn::State state = vpn::GetState();
  // CI preview only: lets the screenshot tour show the ready/connecting/
  // connected faces of the tab before any provider is wired in.
  if (st_->vpnDemo > 0) state = (vpn::State)st_->vpnDemo;

  ImGui::Dummy(ImVec2(0, 4));
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::SetWindowFontScale(1.3f);
  ImGui::TextUnformatted(Tr("vpn", lang));
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PopStyleColor();

  // What the VPN is and what it does, in the same card the other tabs use.
  ImGui::PushStyleColor(ImGuiCol_ChildBg, t.card);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12 * scale_);
  ImGui::BeginChild("##vpnwhat", ImVec2(0, 0),
                    ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::TextWrapped("%s", Tr("vpn_desc", lang));
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("vpn_how", lang));
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::TextWrapped("%s", Tr("vpn_limits", lang));
  ImGui::PopStyleColor();
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();

  ImGui::Dummy(ImVec2(0, 10));

  // Exit picker: one row per country that has a relay right now, each with its
  // flag and its relay count. Flags are drawn, not emoji: Windows shows the two
  // letters for a flag emoji and ImGui's font has no flag glyphs at all.
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Tr("vpn_location", lang));
  ImGui::SameLine(0, 14 * scale_);

  const relays::Snapshot rs = relays::Current();
  const std::string selCode = relays::SelectedCode();
  relays::Country selCountry;
  const bool haveSel = relays::FindSelected(&selCountry);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float flagW = 24 * scale_;
  const float flagH = flagW * 2.0f / 3.0f;
  const float rowH = 30 * scale_;
  const float lineH = ImGui::GetTextLineHeight();

  const float boxW = 260 * scale_;
  const float boxH = 34 * scale_;
  const ImVec2 boxPos = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##vpnlocbox", ImVec2(boxW, boxH));
  const bool boxHover = ImGui::IsItemHovered();
  const ImVec2 boxEnd(boxPos.x + boxW, boxPos.y + boxH);
  dl->AddRectFilled(boxPos, boxEnd, ImGui::GetColorU32(boxHover ? t.cardHi : t.card), 8 * scale_);
  dl->AddRect(boxPos, boxEnd, ImGui::GetColorU32(ImVec4(t.dim.x, t.dim.y, t.dim.z, 0.28f)),
              8 * scale_);
  const float midY = boxPos.y + boxH * 0.5f;
  float textX = boxPos.x + 12 * scale_;
  if (haveSel) {
    DrawFlag(dl, ImVec2(textX, midY - flagH * 0.5f), flagW, selCountry.code.c_str());
    textX += flagW + 10 * scale_;
  }
  // The Arabic UI names the country in Arabic when there is a name for it.
  std::string selName;
  if (haveSel) {
    selName = (lang == 1) ? vpngate::NameArabic(selCountry.code) : std::string();
    if (!selName.empty()) selName = ShapeArabicUtf8(selName);
    else selName = selCountry.name;
  }
  const char* boxLabel = haveSel ? selName.c_str()
                                 : (selCode.empty() ? Tr("vpn_none", lang) : selCode.c_str());
  dl->AddText(ImVec2(textX, midY - lineH * 0.5f),
              ImGui::GetColorU32(haveSel ? t.text : t.dim), boxLabel);
  const ImVec2 ch(boxEnd.x - 20 * scale_, midY - 2 * scale_);
  dl->AddLine(ch, ImVec2(ch.x + 5 * scale_, ch.y + 5 * scale_), ImGui::GetColorU32(t.dim),
              1.6f * scale_);
  dl->AddLine(ImVec2(ch.x + 10 * scale_, ch.y), ImVec2(ch.x + 5 * scale_, ch.y + 5 * scale_),
              ImGui::GetColorU32(t.dim), 1.6f * scale_);

  // Opening the list is one of the moments the list is refreshed.
  if (ImGui::IsItemClicked()) relays::RefreshAsync();
  if (ImGui::IsItemClicked() || st_->vpnList != 0) {
    st_->vpnList = 0;
    ImGui::OpenPopup("##vpnlocpop");
  }
  // The list drops down from the field and stops at the window edge, scrolling
  // instead of running off it.
  const float below = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() -
                      (boxPos.y + boxH) - 16 * scale_;
  const float maxH = below > 120 * scale_ ? (below < 330 * scale_ ? below : 330 * scale_)
                                          : 120 * scale_;
  ImGui::SetNextWindowPos(ImVec2(boxPos.x, boxPos.y + boxH + 6 * scale_));
  ImGui::SetNextWindowSizeConstraints(ImVec2(boxW, 0), ImVec2(boxW, maxH));
  if (ImGui::BeginPopup("##vpnlocpop")) {
    ImDrawList* pl = ImGui::GetWindowDrawList();
    if (rs.countries.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::TextWrapped("%s", Tr("vpn_nolist", lang));
      ImGui::PopStyleColor();
    }
    // In Arabic the list is ordered by the Arabic name, so it reads as a list
    // an Arabic speaker expects rather than one sorted by the English labels.
    std::vector<int> order(rs.countries.size());
    for (int i = 0; i < (int)order.size(); i++) order[i] = i;
    auto logicalName = [&](const relays::Country& c) {
      std::string a = (lang == 1) ? vpngate::NameArabic(c.code) : std::string();
      return a.empty() ? c.name : a;
    };
    if (lang == 1)
      std::sort(order.begin(), order.end(), [&](int a, int b) {
        return logicalName(rs.countries[a]) < logicalName(rs.countries[b]);
      });
    for (int oi = 0; oi < (int)order.size(); oi++) {
      const relays::Country& c = rs.countries[order[oi]];
      const int i = oi;
      ImGui::PushID(i);
      if (ImGui::Selectable("##c", c.code == selCode, 0, ImVec2(boxW - 26 * scale_, rowH))) {
        relays::Select(c.code);
        ImGui::CloseCurrentPopup();
      }
      const ImVec2 rmin = ImGui::GetItemRectMin();
      const ImVec2 rmax = ImGui::GetItemRectMax();
      const float cy = (rmin.y + rmax.y) * 0.5f;
      DrawFlag(pl, ImVec2(rmin.x + 10 * scale_, cy - flagH * 0.5f), flagW, c.code.c_str());
      const std::string shown = (lang == 1) ? ShapeArabicUtf8(logicalName(c)) : c.name;
      pl->AddText(ImVec2(rmin.x + 10 * scale_ + flagW + 10 * scale_, cy - lineH * 0.5f),
                  ImGui::GetColorU32(t.text), shown.c_str());
      char count[48];
      snprintf(count, sizeof count, "%d %s", c.relays, Tr("vpn_relays", lang));
      const ImVec2 cw = ImGui::CalcTextSize(count);
      pl->AddText(ImVec2(rmax.x - cw.x - 10 * scale_, cy - lineH * 0.5f),
                  ImGui::GetColorU32(t.dim), count);
      ImGui::PopID();
    }
    if (rs.stale) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::TextWrapped("%s", Tr("vpn_stale", lang));
      ImGui::PopStyleColor();
    }
    ImGui::EndPopup();
  }
  // A chosen country that dropped out of the list keeps its place and says so.
  // Nothing switches him to another country on its own.
  if (relays::MissingRelay()) {
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    ImGui::TextWrapped("%s", Tr("vpn_no_relay", lang));
    ImGui::PopStyleColor();
  }

  // When the list is not there, or is old, the tab says what happened and gives
  // him the one thing he can do about it. A fetch that fails silently is what
  // made the first report impossible to act on.
  const std::string fetchWhy = relays::LastError();
  const std::string fetchHost = relays::LastHost();
  if (!rs.have || rs.stale) {
    ImGui::Dummy(ImVec2(0, 6));
    if (!fetchWhy.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
      char why[512];
      snprintf(why, sizeof why, "%s %s", Tr("vpn_why", lang), fetchWhy.c_str());
      ImGui::TextWrapped("%s", why);
      ImGui::PopStyleColor();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16 * scale_, 7 * scale_));
    if (ImGui::Button(Lbl("vpn_retry", lang, "vpnretry").c_str())) relays::RefreshAsync();
    ImGui::PopStyleVar(2);
  } else if (fetchHost.rfind("http://", 0) == 0) {
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s", Tr("vpn_mirror", lang));
    ImGui::PopStyleColor();
  }

  ImGui::Dummy(ImVec2(0, 10));

  // In a CI preview the demo state stands in for a configured provider, so the
  // screenshot shows the real faces of the tab.
  const bool configured = vpn::Configured() || st_->vpnDemo > 0;
  const bool connecting = state == vpn::State::Connecting;
  const bool connected = state == vpn::State::Connected;
  const char* btnKey = connected ? "vpn_stop" : (connecting ? "vpn_connecting" : "vpn_start");
  // A disabled Start is the honest face of "no provider yet": the button can
  // only connect once there is an account and a tunnel to connect to.
  const bool canPress = configured && !connecting;
  // A dimmed ImGui button loses its label. A muted fill with readable text
  // says "not yet" without hiding what the button will do.
  ImGui::PushStyleColor(ImGuiCol_Button, !canPress ? Mix(t.card, t.accent, 0.22f)
                                     : connected ? Mix(t.card, t.danger, 0.8f)
                                                 : Mix(t.card, t.accent, 0.85f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, !canPress ? Mix(t.card, t.accent, 0.22f)
                                                : connected ? Mix(t.card, t.danger, 0.95f) : t.accent);
  ImGui::PushStyleColor(ImGuiCol_Text, canPress ? ImVec4(0.07f, 0.08f, 0.10f, 1.0f) : t.dim);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10 * scale_);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30 * scale_, 11 * scale_));
  if (ImGui::Button(Lbl(btnKey, lang, "vpnbtn").c_str()) && canPress) {
    if (connected) {
      vpn::Stop();
    } else {
      // Start re-reads the list too: the exit it connects through should be one
      // that had a relay a moment ago, not one from half an hour back.
      relays::RefreshAsync();
      vpn::Start(vpn::LocationId());
    }
  }
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(3);

  ImGui::Dummy(ImVec2(0, 10));
  const char* stKey = "vpn_noprovider";
  ImVec4 stCol = Mix(t.card, t.dim, 0.3f);
  if (state == vpn::State::Ready) { stKey = "vpn_ready"; stCol = Mix(t.card, t.accent, 0.3f); }
  else if (state == vpn::State::Connecting) { stKey = "vpn_connecting"; stCol = Mix(t.card, t.accent2, 0.3f); }
  else if (state == vpn::State::Connected) { stKey = "vpn_on"; stCol = Mix(t.card, t.good, 0.35f); }
  else if (state == vpn::State::Error) { stKey = "vpn_error"; stCol = Mix(t.card, t.danger, 0.35f); }
  Pill(Tr(stKey, lang), stCol, t.text);

  // Connected names the server, not only the country: the relays are other
  // people's machines, so which one carries the traffic is his to see.
  if (connected) {
    std::string host = vpn::RelayHost();
    if (host.empty() && st_->vpnDemo > 0) {
      vpngate::Relay demoRelay;
      if (relays::PickRelay(selCode, demoRelay)) host = demoRelay.ip;
    }
    if (!host.empty()) {
      ImGui::Dummy(ImVec2(0, 6));
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      char via[192];
      snprintf(via, sizeof via, "%s %s", Tr("vpn_via", lang), host.c_str());
      ImGui::TextWrapped("%s", via);
      ImGui::PopStyleColor();
    }
  }

  ImGui::Dummy(ImVec2(0, 8));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr(configured ? "vpn_note_ready" : vpn::ProblemKey(), lang));
  const char* ek = vpn::ErrorKey();
  if (state == vpn::State::Error && ek && ek[0]) {
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    ImGui::TextWrapped("%s", Tr(ek, lang));
    ImGui::PopStyleColor();
  }
  ImGui::PopStyleColor();
}

// ---- Voice Fix tab: consented download of TalkU's official installer ------
enum class VfDl { Idle = 0, Confirm = 2, Fetching = 3, Downloading = 4, Verifying = 5, Ready = 6, Failed = 7 };
static std::atomic<VfDl> g_vfState{VfDl::Idle};
static std::atomic<uint64_t> g_vfGot{0}, g_vfTotal{0};
static std::thread g_vfThread;
static std::mutex g_vfMtx;
static std::string g_vfErr, g_vfTag;
static std::wstring g_vfFile;

static void VfFail(const std::string& err) {
  {
    std::lock_guard<std::mutex> lk(g_vfMtx);
    g_vfErr = err;
  }
  g_vfState = VfDl::Failed;
}

static void VfStartDownload() {
  if (g_vfThread.joinable()) g_vfThread.join();
  g_vfGot = 0;
  g_vfTotal = 0;
  g_vfState = VfDl::Fetching;
  g_vfThread = std::thread([] {
    TalkURelease rel;
    std::string err;
    if (!FetchTalkURelease(rel, err)) return VfFail(err);
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      g_vfTag = rel.tag;
    }
    g_vfState = VfDl::Downloading;
    std::wstring out = TalkUDownloadPath();
    if (!DownloadTalkU(rel, out, &g_vfGot, &g_vfTotal, err)) return VfFail(err);
    g_vfState = VfDl::Verifying;
    std::string hex;
    if (!Sha256FileHex(out, hex, err)) {
      DeleteFileW(out.c_str());
      return VfFail(err);
    }
    if (hex != rel.sha256) {
      DeleteFileW(out.c_str());
      return VfFail("the downloaded file does not match the hash GitHub publishes - deleted it, nothing was installed");
    }
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      g_vfFile = out;
    }
    g_vfState = VfDl::Ready;
  });
}

void UiRuntime::drawVoiceFix() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  static bool previewDone = false;
  if (!previewDone && st_->vfPreview) {
    previewDone = true;
    g_vfState = (VfDl)st_->vfPreview;
    if (st_->vfPreview == 4) {
      g_vfTotal = 7737172;
      g_vfGot = 2600000;
    }
    if (st_->vfPreview == 6) {
      g_vfTag = "v3.0";
      g_vfFile = TalkUDownloadPath();
    }
  }
  static TalkUInfo tu;
  static double lastScan = -100.0;
  double now = ImGui::GetTime();
  if (now - lastScan > 5.0) {
    tu = DetectTalkU();
    lastScan = now;
  }

  ImGui::Dummy(ImVec2(0, 4));
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  ImGui::SetWindowFontScale(1.3f);
  ImGui::TextUnformatted(Tr("vf_head", lang));
  ImGui::SetWindowFontScale(1.0f);
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::TextWrapped("%s", Tr("vf_desc", lang));
  ImGui::Dummy(ImVec2(0, 6));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextWrapped("%s", Tr("vf_honest", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 12));
  if (tu.installed) {
    Pill(Tr("vf_found", lang), Mix(t.card, t.accent, 0.35f), t.text);
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    if (!tu.version.empty())
      ImGui::Text("%s: %s", Tr("vf_version", lang), Narrow(tu.version).c_str());
    ImGui::TextWrapped("%s: %s", Tr("vf_path", lang), Narrow(tu.exe).c_str());
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button(Lbl("vf_open", lang, "vfopen").c_str()))
      ShellExecuteW(hwnd_, L"open", tu.exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return;
  }

  Pill(Tr("vf_missing", lang), Mix(t.card, t.accent2, 0.25f), t.text);
  ImGui::Dummy(ImVec2(0, 6));
  VfDl dl = g_vfState.load();
  if (dl == VfDl::Idle) {
    // The consent wording stays on the page beside the button, so the single
    // press is informed consent (no extra confirmation screen).
    ImGui::TextWrapped("%s", Tr("vf_consent", lang));
    ImGui::Dummy(ImVec2(0, 6));
    if (ImGui::Button(Lbl("vf_install", lang, "vfinst").c_str())) VfStartDownload();
    ImGui::SameLine();
    if (ImGui::SmallButton(Lbl("vf_or_page", lang, "vfpage").c_str()))
      ShellExecuteW(hwnd_, L"open", L"https://github.com/xmope/TalkU/releases", nullptr, nullptr,
                    SW_SHOWNORMAL);
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextWrapped("%s", Tr("vf_get_hint", lang));
    ImGui::PopStyleColor();
  } else if (dl == VfDl::Fetching || dl == VfDl::Downloading || dl == VfDl::Verifying) {
    const char* key = dl == VfDl::Fetching ? "vf_fetching" : dl == VfDl::Downloading ? "vf_downloading" : "vf_verifying";
    ImGui::TextUnformatted(Tr(key, lang));
    uint64_t got = g_vfGot.load(), total = g_vfTotal.load();
    if (dl == VfDl::Downloading && total > 0) {
      char ov[64];
      std::snprintf(ov, sizeof ov, "%.1f / %.1f MB", got / 1048576.0, total / 1048576.0);
      ImGui::ProgressBar((float)((double)got / (double)total), ImVec2(-1, 0), ov);
    }
  } else if (dl == VfDl::Ready) {
    std::string tag;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      tag = g_vfTag;
    }
    ImGui::TextWrapped("%s (%s)", Tr("vf_ready", lang), tag.c_str());
    ImGui::Dummy(ImVec2(0, 6));
    if (ImGui::Button(Lbl("vf_run", lang, "vfrun").c_str())) {
      std::wstring f;
      {
        std::lock_guard<std::mutex> lk(g_vfMtx);
        f = g_vfFile;
      }
      if (!f.empty()) ShellExecuteW(hwnd_, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(Lbl("vf_cancel", lang, "vfdel").c_str())) {
      std::wstring f;
      {
        std::lock_guard<std::mutex> lk(g_vfMtx);
        f = g_vfFile;
        g_vfFile.clear();
      }
      if (!f.empty()) DeleteFileW(f.c_str());
      g_vfState = VfDl::Idle;
    }
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent2);
    ImGui::TextWrapped("%s", Tr("vf_failed", lang));
    ImGui::PopStyleColor();
    std::string e;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      e = g_vfErr;
    }
    if (!e.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      ImGui::TextWrapped("%s", e.c_str());
      ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button(Lbl("vf_retry", lang, "vfretry").c_str())) VfStartDownload();
    ImGui::SameLine();
    if (ImGui::Button(Lbl("vf_cancel", lang, "vfcancel2").c_str())) g_vfState = VfDl::Idle;
  }
}
