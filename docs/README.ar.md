<div dir="rtl">

# Renet — لعب جماعي محلي وعبر PurrNet للعبة Vagante

<p align="center" dir="ltr">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <b>العربية</b> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** هو تعديل (Mod) **مفتوح المصدر** (C17 / C++17، بنية x86 بمعمارية 32 بت) يستبدل نظام الاتصال الجماعي في لعبة **Vagante** بطبقة **[PurrNet Cheetah](https://purrnet.dev)** الأصلية:

- **عبر الإنترنت دون فتح منافذ (Port Forwarding) ودون خوادم Steam**، باستخدام رمز غرفة من 6 أحرف عبر مرحّل **PurrLay** الرسمي (بما في ذلك منطقة **`brazil`**) أو مرحّل WebRTC خاص بك.
- **عبر الشبكة المحلية (LAN) / عنوان IP مباشر / VPN** (مثل Radmin وZeroTier وTailscale) مع اكتشاف تلقائي للغرف المحلية.
- **دون بث فيديو** (بديل مباشر لـ Parsec / Remote Play): يشغّل كل لاعب نسخته الأصلية من Vagante بمعدل إطارات كامل مع لوحة المفاتيح أو يد التحكم الخاصة به.

> **ملفات اللعبة الأصلية تبقى سليمة:** لا يقوم Renet **أبدًا** بتعديل `vagante.exe` أو `data.vra` أو `steam_api.dll` على القرص.

---

## لماذا هو مجرد ملف `version.dll`؟ (ولماذا يمكنك الوثوق به)

من الطبيعي أن تكون حذرًا عندما يطلب منك تعديل وضع ملف `.dll` داخل مجلد اللعبة. إليك كيف يعمل بالتحديد وكيف تتحقق منه بنفسك:

1. **لماذا يحمل الاسم `version.dll`؟**
   يستورد الملف التنفيذي `vagante.exe` مكتبة Windows المسماة `VERSION.dll` لقراءة معلومات الإصدار. عند وضع `version.dll` بجانب اللعبة، يقوم Windows بتحميلها تلقائيًا (تقنية قياسية تُعرف بـ *DLL Proxy*). يتم تمرير جميع **الدوال الـ 17 الأصلية** من `SysWOW64\version.dll` بشكل طبيعي (`src/version_proxy.cpp` و`src/version.def`).

2. **ماذا يفعل Renet (وماذا لا يفعل)**
   - ✅ يعترض **في الذاكرة فقط** استدعاءات الشبكة/اللوبي في `steam_api.dll` (تبقى الإنجازات وWorkshop ويد التحكم تعمل عند تشغيل Steam).
   - ✅ يفتح منافذ UDP محلية (`7777` ومكتشف الشبكة المحلية `47777`).
   - ✅ يتصل بالمرحّل العام `https://purrtransport.purrservers.com` (أو المرحّل الذي تحدده في `Renet/renet.ini`) فقط في وضع `hybrid` أو `purrnet`.
   - ✅ يرسم لوحة `F9` وشارة الحالة باستخدام OpenGL/GDI+.
   - ❌ **لا** يعدّل `vagante.exe` أو `data.vra` أو `steam_api.dll`.
   - ❌ **لا** يصل إلى الملفات الشخصية أو المتصفح أو كلمات المرور أو Discord ولا ينفذ أوامر نظام.
   - ❌ **لا** يعدّل سجل Windows (Registry) ولا يثبت خدمات أو تشغيل تلقائي.
   - ❌ **لا** ينزّل أي ملفات تنفيذية أو مكتبات خارجية.

3. **مفتوح المصدر بنسبة 100% وقابل للبناء بنفسك**
   - الكود المصدري الكامل موجود في [`src/`](../src/).
   - طبقة **PurrNet Cheetah** في [`third_party/purrnet/`](../third_party/purrnet/) هي الكود الرسمي برخصة MIT (تفاصيل الإصدار في [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt) والرخصة في [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - يمكنك بناء ملف `version.dll` الخاص بك بتشغيل `compile.cmd`.

4. **بخصوص تنبيهات مضادات الفيروسات (إنذار كاذب)**
   قد تُطلق ملفات DLL الصغيرة غير الموقعة رقميًا بشهادة تجارية تحذيرات استدلالية عامة. يمكنك التحقق من سلامة إصدار `v1.0.1` عبر بصمة SHA-256:

<div dir="ltr">

```cmd
certutil -hashfile version.dll SHA256
```

**SHA-256 (`v1.0.1` — `version.dll`):**
```
ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
```

</div>

---

## طريقة التثبيت

1. نزّل `version.dll` من صفحة **[Releases](https://github.com/thezenba/Renet/releases)** (أو ابنه باستخدام `compile.cmd`).
2. أغلق لعبة Vagante.
3. انسخ `version.dll` إلى مجلد اللعبة الرئيسي **بجانب `vagante.exe`**.
   - *(اختياري)* إذا قمت باستنساخ المستودع داخل مجلد `Renet\`، شغّل `Renet\Instalar.cmd`.
4. افتح اللعبة واضغط **`F9`**.

> لا حاجة لإضافة `renet.ini`؛ سيتم إنشاء مجلد `Renet\` تلقائيًا بوضع **`hybrid`** (LAN + PurrNet).  
> يجب أن يستخدم جميع اللاعبين **نفس إصدار Vagante** (ونفس تعديلات اللعب إن وجدت).

---

## طريقة الإزالة (خلال 5 ثوانٍ دون ترك أي أثر)

1. **أغلق لعبة Vagante.**
2. **احذف ملف `version.dll`** من مجلد اللعبة *(أو شغّل `Renet\Desinstalar.cmd`)*.
3. *(اختياري)* احذف مجلد **`Renet\`** لإزالة الإعدادات والسجلات.

لأن `vagante.exe` و`data.vra` و`steam_api.dll` لم تتغير إطلاقًا، تعود اللعبة فورًا إلى حالتها الأصلية دون الحاجة للتحقق من سلامة الملفات في Steam.

> **نصيحة:** لتعطيل Renet مؤقتًا دون حذف الملف، اضغط **`F9`** داخل اللعبة واختر الوضع **Steam Original**.

---

## طريقة اللعب

- **عبر الإنترنت (رمز غرفة من 6 أحرف):** يضغط المضيف **`F9`** ثم **Hospedar Partida** ثم **Copiar** لمشاركة الرمز. يضغط بقية اللاعبين **`F9`** ثم **Colar** (أو `Ctrl+V`) ثم **Entrar na Sala**.
- **LAN / VPN / IP مباشر:** تظهر الغرفة تلقائيًا في قائمة LAN داخل لوحة **`F9`**، أو أدخل `IP:7777` ثم اضغط **Conectar IP**.
- **الأوضاع (`F9` أو `Renet/renet.ini`):** `hybrid` (الافتراضي: LAN + PurrNet)، `local`، `purrnet`، `steam`.

> **ملاحظة:** نصوص واجهة لوحة `F9` داخل اللعبة تظهر حاليًا باللغة البرتغالية.

---

## الإعدادات والبناء

<div dir="ltr">

```ini
[renet]
mode=hybrid
player_name=
udp_port=7777
discovery_port=47777
relay_url=https://purrtransport.purrservers.com
project_key=
pass_through_steam=1
show_hud=1
```

</div>

خيارات سطر الأوامر (CLI): `--renet-host`، `--renet-join <CODE>`، `--renet-ip <IP:PORT>`، `--renet-name <NAME>`، `--renet-port <PORT>`، `--renet-mode <MODE>`، `--renet-relay <URL>`، `--renet-id <N>`.  
متوافق مع **`VaganteContinue.dll`** و**`NGPlusTrainer` (`dinput8.dll`)** و**`openal32.dll`**.  
البناء (Visual Studio Build Tools x86، C17/C++17، ربط ثابت `/MT`): `compile.cmd`.

---

## الحقوق والتراخيص

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): رخصة MIT ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)، الكود المرجعي في [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).

</div>
