#include "ui/i18n.h"
#include "ui/arabic.h"
#include <string>
#include <unordered_map>

namespace {
struct Entry { const char* key; const char* en; const char* ar; };
const Entry kEntries[] = {
    {"apps", "Apps", "التطبيقات"},
    {"game", "Game Mode", "وضع الألعاب"},
    {"ping", "Ping Guard", "حارس البينج"},
    {"settings", "Settings", "الإعدادات"},
    {"about", "About", "حول"},
    {"app", "App", "التطبيق"},
    {"down", "Download", "التحميل"},
    {"up", "Upload", "الرفع"},
    {"limit_down", "Limit down (KB/s)", "حد التحميل (ك.ب/ث)"},
    {"limit_up", "Limit up (KB/s)", "حد الرفع (ك.ب/ث)"},
    {"block", "Block", "حظر"},
    {"status", "Status", "الحالة"},
    {"unlimited", "0 = unlimited", "٠ = بلا حد"},
    {"st_ok", "Normal", "عادي"},
    {"st_blocked", "Blocked", "محظور"},
    {"st_throttled", "Throttled", "مُقيَّد"},
    {"st_game", "Game", "لعبة"},
    {"st_allowed", "Allowed", "مسموح"},
    {"protected", "Ready", "جاهز"},
    {"game_on", "Game mode ON", "وضع الألعاب شغال"},
    {"game_detected", "Game detected - press to enter game mode", "فيه لعبة شغالة - اضغط لدخول وضع الألعاب"},
    {"gm_on", "Game mode ON", "وضع الألعاب شغال"},
    {"gm_only", "Only this and the allowed apps stay online:", "بس ده والتطبيقات المسموحة هيفضلوا على النت:"},
    {"ping_on", "Ping Guard active", "حارس البينج يعمل"},
    {"panic_on", "PANIC MUTE: all non-game traffic blocked", "كتم الطوارئ: كل غير الألعاب محظور"},
    {"engine_off", "Engine offline", "المحرك متوقف"},
    {"game_toggle", "Game Mode", "وضع الألعاب"},
    {"game_hint", "Nothing changes on its own. When a game from the list runs, the game-mode button appears on screen. The network only narrows after you press it.",
     "مفيش أي حاجة بتتغير لوحدها. لما لعبة من القائمة تشتغل، زرار وضع الألعاب يظهر على الشاشة. النت بيتظبط بس لما تضغطه."},
    {"detected", "Detected game", "اللعبة المكتشفة"},
    {"no_game", "No game running", "مفيش لعبة شغالة"},
    {"launcher", "Launcher running, waiting for the game", "اللانشر شغال، مستني اللعبة"},
    {"enter_gm", "Enter game mode", "دخول وضع الألعاب"},
    {"exit_gm", "Exit", "خروج"},
    {"mode_title", "What happens to other apps", "بيحصل إيه للتطبيقات التانية"},
    {"mode_cut", "Cut them off completely", "قطع النت عنهم خالص"},
    {"mode_slow", "Slow them to the background limit", "تبطيئهم لحد السرعة الخلفية"},
    {"bg_limit", "Background speed limit (KB/s)", "حد السرعة الخلفية (ك.ب/ث)"},
    {"allow_list", "Allowed in game mode", "المسموح لهم في وضع الألعاب"},
    {"allow_hint", "Discord is allowed by default. Add anything else that has to stay online while you play.",
     "ديسكورد مسموح افتراضياً. ضيف أي حاجة تانية لازم تفضل على النت وانت بتلعب."},
    {"add_running", "Add a running app", "إضافة تطبيق شغّال"},
    {"add_manual", "Add by exe name", "إضافة باسم الملف"},
    {"add", "Add", "إضافة"},
    {"remove", "Remove", "حذف"},
    {"overlay_btn", "On-screen game-mode button", "زرار وضع الألعاب على الشاشة"},
    {"overlay_hint", "Appears over the game the moment it is detected. Exclusive-fullscreen games can hide overlays; there Ctrl+Alt+G does the same job.",
     "بيظهر فوق اللعبة أول ما تتكشف. الألعاب بالـ fullscreen الحصري ممكن تخفي الزرار؛ ساعتها Ctrl+Alt+G بيعمل نفس الشغل."},
    {"games_list", "Games to watch for", "الألعاب اللي يراقبها"},
    {"gm_hotkey", "Ctrl + Alt + G enters and exits game mode", "Ctrl + Alt + G لدخول وخروج وضع الألعاب"},
    {"ping_toggle", "Smart Ping Guard", "حارس البينج الذكي"},
    {"ping_hint", "If ping rises above its normal level, background apps are slowed until it settles.",
     "إذا ارتفع البينج عن مستواه الطبيعي يتم إبطاء التطبيقات الخلفية حتى يستقر."},
    {"ping_target", "Ping target", "هدف البينج"},
    {"ping_thresh", "Allowed rise (ms)", "الارتفاع المسموح (مللي ثانية)"},
    {"ping_now", "Ping", "البينج"},
    {"ping_base", "Normal level", "المستوى الطبيعي"},
    {"theme", "Theme", "المظهر"},
    {"language", "Language", "اللغة"},
    {"autostart", "Start with Windows (silent, in tray)", "التشغيل مع ويندوز (بصمت في الدرج)"},
    {"osd", "Floating speed pill (OSD)", "شريط السرعة العائم"},
    {"hotkey", "Panic Mute hotkey: Ctrl + Alt + M", "اختصار كتم الطوارئ: Ctrl + Alt + M"},
    {"panic_btn", "Panic Mute", "كتم الطوارئ"},
    {"tray_hint", "Closing the window keeps FlowLock running in the tray and frees the interface memory.",
     "إغلاق النافذة يُبقي FlowLock شغّالاً في الدرج ويحرّر ذاكرة الواجهة."},
    {"open", "Open FlowLock", "فتح FlowLock"},
    {"quit", "Quit", "خروج"},
    {"total", "Total", "الإجمالي"},
    {"no_data", "Waiting for traffic...", "بانتظار حركة الشبكة..."},
    {"eng_err", "The network engine could not start", "تعذّر تشغيل محرك الشبكة"},
    {"about_tag", "Free network manager for gamers", "مدير شبكة مجاني للاعبين"},
    {"about_desc", "Per-app speeds, speed limits and one-click block. When a game is running, one press narrows the connection to the game and Discord, and everything else waits.",
     "سرعات لكل تطبيق، حدود سرعة، وحظر بضغطة. ولما لعبة تشتغل، ضغطة واحدة تخلي النت للعبة وديسكورد بس، والباقي يستنى."},
    {"about_engine", "Engine: WinDivert 2.2.2 (Microsoft-signed driver), TCP/UDP shaping in user mode, Administrator required.",
     "المحرك: WinDivert 2.2.2 (درايفر موقّع من مايكروسوفت)، تشكيل TCP/UDP من وضع المستخدم، ومحتاج صلاحيات المدير."},
    {"about_license", "Free and open source, MIT licence.", "مجاني ومفتوح المصدر، برخصة MIT."},
    {"about_repo", "Source code", "الكود المصدري"},
    {"about_keys", "Hotkeys: Ctrl+Alt+M panic mute, Ctrl+Alt+G game mode.", "الاختصارات: Ctrl+Alt+M كتم الطوارئ، Ctrl+Alt+G وضع الألعاب."},
    {"about_thanks", "Driver by basil00 (WinDivert). Interface by Dear ImGui. Built for one gamer's PC and shared as it is.",
     "الدرايفر من basil00 (WinDivert). الواجهة بـ Dear ImGui. اتعمل لجهاز لاعب واحد وبيتشارك زي ما هو."},
    {"version", "Version", "الإصدار"},
};

std::unordered_map<std::string, std::string>& Cache() {
  static std::unordered_map<std::string, std::string> c;
  return c;
}
}  // namespace

const char* Tr(const char* key, int lang) {
  for (const auto& e : kEntries) {
    if (std::string(e.key) == key) {
      if (lang == 0) return e.en;
      std::string ck = std::string("ar:") + key;
      auto& c = Cache();
      auto it = c.find(ck);
      if (it == c.end()) it = c.emplace(ck, ShapeArabicUtf8(e.ar)).first;
      return it->second.c_str();
    }
  }
  return key;
}

std::string Lbl(const char* key, int lang, const char* id) {
  return std::string(Tr(key, lang)) + "###" + id;
}
