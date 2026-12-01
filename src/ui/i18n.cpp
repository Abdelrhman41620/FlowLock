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
    {"protected", "Ready", "جاهز"},
    {"game_on", "Game running: background apps limited", "لعبة تعمل: التطبيقات الخلفية مقيّدة"},
    {"ping_on", "Ping Guard active", "حارس البينج يعمل"},
    {"panic_on", "PANIC MUTE: all non-game traffic blocked", "كتم الطوارئ: كل غير الألعاب محظور"},
    {"engine_off", "Engine offline", "المحرك متوقف"},
    {"game_toggle", "Auto Game Mode", "وضع الألعاب التلقائي"},
    {"game_hint", "When a game from the list is running, every other app is limited to the background speed below.",
     "عند تشغيل لعبة من القائمة يتم تقييد باقي التطبيقات بالسرعة الخلفية أدناه."},
    {"bg_limit", "Background speed limit (KB/s)", "حد السرعة الخلفية (ك.ب/ث)"},
    {"games_list", "Games list", "قائمة الألعاب"},
    {"add_running", "Add a running app", "إضافة تطبيق شغّال"},
    {"add_manual", "Add by exe name", "إضافة باسم الملف"},
    {"add", "Add", "إضافة"},
    {"remove", "Remove", "حذف"},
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
