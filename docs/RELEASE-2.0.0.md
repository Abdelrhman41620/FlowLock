# FlowLock 2.0.0

Draft for the GitHub release body. Not published: it goes out with the tag, after the
audit and the clean-machine run.

## English

A new look, and the same engine underneath.

The whole window is rebuilt on the approved design: soft glass cards on a deeper
background, one typeface across every screen at three sizes, and Arabic set in the same
type as English instead of a fallback face. The Apps screen draws every app with its own
icon, taken from the app's own file and drawn bare - no plate, no border, no letter in
its place. Hovering a row opens a panel that says what a narrow row leaves out, and it
wraps inside the card instead of running past it. The line test has its own card showing
what it is doing and what it measured, and the address it measures against can be
changed in Settings.

Two defects found while proving this build: the uninstaller now removes the service's
copy of the rules in ProgramData, so an uninstall leaves nothing of FlowLock behind; and
every symbol the window draws is now a character the bundled font actually carries, with
the two arrows in front of the rates drawn rather than typeset, so nothing renders as a
question mark at any scale.

Nothing about the engine changed in this release: the same shaping, the same game mode,
the same VPN, the same limits. Install over your current version; your settings are kept.

One limit to know about: a per-app speed limit is enforced from 200 KB/s up. The field holds that as its floor and shows the number it will enforce, so a lower value is raised to 200 rather than accepted and quietly ignored.

One known limit: an app whose name is written in a script outside Latin-1 and Arabic (Chinese, Cyrillic, and so on) still draws as question marks in the apps list. Its icon, its numbers and its limits all work; only the name cannot be drawn with the fonts the app carries. Fixing that means shipping a much larger font set, and it is not in this release.

## العربية

شكل جديد، ونفس المحرك من جوه.

النافذة كلها اتعملت من جديد على التصميم اللي وافقت عليه: كروت زجاج ناعمة على خلفية أغمق،
وخط واحد في كل الشاشات بتلات مقاسات، والعربي بنفس خط الإنجليزي مش خط بديل. وشاشة
التطبيقات بقت بترسم كل تطبيق بأيقونته هو، ماخوذة من ملف التطبيق نفسه ومرسومة من غير أي
خلفية ولا إطار ولا حرف مكانها. ولما تقف على صف، بانل صغير بيقولك الصف الضيق بيخبّي إيه،
وبيعمل سطور جوه الكارت مش بره. واختبار السرعة بقى ليه كارت بيوريك هو بيعمل إيه وطلع كام،
وتقدر تغيّر العنوان اللي بيقيس عليه من الإعدادات.

وعيبين اتلاقوا وإحنا بنجرّب النسخة دي: إزالة التطبيق بقت بتمسح نسخة القواعد اللي في
ProgramData، فمفيش حاجة من FlowLock بتفضل على الجهاز بعد الإزالة؛ وكل رمز في النافذة بقى
حرف موجود فعلًا في الخط اللي جوه التطبيق، والسهمين اللي قبل السرعات مرسومين مش مكتوبين،
فمفيش حاجة بتظهر علامة استفهام على أي مقاس.

ومفيش حاجة في المحرك اتغيرت في النسخة دي: نفس التحكم في السرعات، ونفس وضع الألعاب، ونفس
الـVPN، ونفس الحدود. سطّب فوق النسخة اللي عندك، وإعداداتك بتفضل زي ما هي.

وفيه حاجة واحدة تخص الحدود: حد السرعة لأي تطبيق بيتطبق من 200 كيلوبايت في الثانية وطالع. الخانة بتمسك الرقم ده كأقل حاجة وبتوريك الرقم اللي هيتطبق فعلًا، فأي رقم أقل بيترفع لـ200 بدل ما يتقبل ويتجاهل من غير ما تعرف.

وفيه حاجة معروفة ناقصة: أي تطبيق اسمه مكتوب بحروف غير اللاتيني والعربي (صيني، روسي، وغيره) لسه بيظهر في لستة التطبيقات بعلامات استفهام. أيقونته وأرقامه وحدوده كلها شغالة؛ الاسم بس مش بيتقدر يتكتب بخطوط التطبيق. حل ده معناه شحن خطوط أكبر بكتير، ومش في النسخة دي.
