# Renet — Vagante के लिए लोकल और PurrNet मल्टीप्लेयर मॉड

<p align="center">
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
  <a href="README.ar.md">العربية</a> |
  <b>हिन्दी</b>
</p>

**Renet** एक **ओपन-सोर्स** मॉड (C17 / C++17, 32-बिट x86) है जो **Vagante** के मल्टीप्लेयर ट्रांसपोर्ट को नेटिव **[PurrNet Cheetah](https://purrnet.dev)** नेटवर्क लेयर से बदल देता है:

- **बिना पोर्ट फॉरवर्डिंग और बिना Steam सर्वर के इंटरनेट पर खेलें**, 6-अक्षर के रूम कोड और आधिकारिक **PurrLay** रिले (**`brazil`** रीजन सहित) या अपने WebRTC रिले के माध्यम से।
- **LAN / डायरेक्ट IP / VPN** (Radmin, ZeroTier, Tailscale) और ऑटो लोकल नेटवर्क डिस्कवरी सपोर्ट।
- **कोई वीडियो स्ट्रीमिंग नहीं** (Parsec / Remote Play का सीधा विकल्प): हर खिलाड़ी अपने PC पर पूरा नेटिव Vagante अपने कीबोर्ड या कंट्रोलर से खेलता है।

> **ओरिजिनल गेम फ़ाइलें सुरक्षित रहती हैं:** Renet डिस्क पर `vagante.exe`, `data.vra`, या `steam_api.dll` को **कभी** संशोधित नहीं करता।

---

## यह सिर्फ़ एक `version.dll` क्यों है? (और आप इस पर भरोसा क्यों कर सकते हैं)

किसी भी मॉड के लिए गेम फ़ोल्डर में `.dll` रखते समय सतर्क रहना बिल्कुल सामान्य है। यह इस प्रकार काम करता है और आप इसे खुद जाँच सकते हैं:

1. **इसका नाम `version.dll` क्यों है?**
   ओरिजिनल `vagante.exe` वर्ज़न जानकारी पढ़ने के लिए Windows की `VERSION.dll` इम्पोर्ट करता है। जब `version.dll` गेम फ़ोल्डर में मौजूद होती है, तो Windows उसे अपने आप लोड करता है (*DLL Proxy* तकनीक)। `SysWOW64\version.dll` के सभी **17 ओरिजिनल एक्सपोर्ट्स** सामान्य रूप से फ़ॉरवर्ड होते हैं (`src/version_proxy.cpp` और `src/version.def`)।

2. **Renet क्या करता है (और क्या नहीं)**
   - ✅ **सिर्फ़ मेमोरी में** `steam_api.dll` के नेटवर्किंग/लॉबी कॉल इंटरसेप्ट करता है (Steam खुला हो तो Achievements, Workshop और कंट्रोलर काम करते रहते हैं)।
   - ✅ लोकल खेल के लिए UDP सॉकेट (`7777` और LAN बीकन `47777`) खोलता है।
   - ✅ केवल `hybrid` या `purrnet` मोड में `https://purrtransport.purrservers.com` (या `Renet/renet.ini` में सेट किए गए रिले) से जुड़ता है।
   - ✅ OpenGL/GDI+ के ज़रिये `F9` पैनल और छोटा स्टेटस बैज दिखाता है।
   - ❌ `vagante.exe`, `data.vra`, या `steam_api.dll` में कोई बदलाव नहीं करता।
   - ❌ पर्सनल फ़ाइलें, ब्राउज़र, पासवर्ड या Discord एक्सेस नहीं करता और कोई सिस्टम कमांड नहीं चलाता।
   - ❌ Windows Registry नहीं बदलता और कोई सर्विस या ऑटो-स्टार्ट इंस्टॉल नहीं करता।
   - ❌ कोई बाहरी EXE या DLL डाउनलोड नहीं करता।

3. **100% ओपन-सोर्स और खुद कंपाइल करने योग्य**
   - पूरा सोर्स कोड [`src/`](../src/) में उपलब्ध है।
   - [`third_party/purrnet/`](../third_party/purrnet/) में मौजूद **PurrNet Cheetah** आधिकारिक MIT लाइसेंस वाला कोड है (कमिट: [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), लाइसेंस: [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE))।
   - आप `compile.cmd` चलाकर खुद अपनी `version.dll` बना सकते हैं।

4. **एंटीवायरस चेतावनी (फ़ॉल्स पॉज़िटिव)**
   बिना पेड कोड-साइनिंग सर्टिफिकेट वाली छोटी DLL पर कभी-कभी सामान्य ह्यूरिस्टिक चेतावनी आ सकती है। `v1.0.1` रिलीज़ फ़ाइल का SHA-256 सत्यापित करें:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`):**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## इंस्टॉलेशन

1. **[Releases](https://github.com/thezenba/Renet/releases)** से `version.dll` डाउनलोड करें (या `compile.cmd` से बिल्ड करें)।
2. Vagante बंद करें।
3. `version.dll` को गेम के मुख्य फ़ोल्डर में **`vagante.exe` के बगल में** रखें।
   - *(वैकल्पिक)* अगर रिपॉज़िटरी `Renet\` फ़ोल्डर में क्लोन की है, तो `Renet\Instalar.cmd` चलाएँ।
4. Vagante खोलें और **`F9`** दबाएँ।

> `renet.ini` की ज़रूरत नहीं है; यह **`hybrid`** मोड (LAN + PurrNet) में अपने आप बन जाता है।  
> सभी खिलाड़ियों के पास **Vagante का समान वर्ज़न** (और समान गेमप्ले मॉड) होना चाहिए।

---

## अनइंस्टॉल कैसे करें (5 सेकंड में, बिना किसी निशान के)

1. **Vagante बंद करें।**
2. गेम फ़ोल्डर से **`version.dll` डिलीट करें** *(या `Renet\Desinstalar.cmd` चलाएँ)*।
3. *(वैकल्पिक)* सेटिंग्स और लॉग हटाने के लिए **`Renet\`** फ़ोल्डर डिलीट करें।

क्योंकि `vagante.exe`, `data.vra` और `steam_api.dll` कभी नहीं बदलते, गेम तुरंत ओरिजिनल हालत में लौट आता है — Steam में फ़ाइल वेरिफाई करने की भी ज़रूरत नहीं।

> **टिप:** फ़ाइल डिलीट किए बिना Renet को अस्थायी रूप से बंद करने के लिए गेम में **`F9`** दबाएँ और मोड **Steam Original** चुनें।

---

## कैसे खेलें

- **इंटरनेट (6-अक्षर रूम कोड):** होस्ट **`F9`** → **Hospedar Partida** → **Copiar** करके कोड साझा करें। बाकी खिलाड़ी **`F9`** → **Colar** (या `Ctrl+V`) → **Entrar na Sala** दबाएँ।
- **LAN / VPN / डायरेक्ट IP:** समान नेटवर्क में रूम **`F9`** की LAN लिस्ट में अपने आप दिखता है, या `IP:7777` डालकर **Conectar IP** दबाएँ।
- **मोड (`F9` या `Renet/renet.ini`):** `hybrid` (डिफ़ॉल्ट: LAN + PurrNet), `local`, `purrnet`, `steam`.

> **नोट:** अभी इन-गेम `F9` पैनल के लेबल पुर्तगाली में दिखाई देते हैं।

---

## कॉन्फ़िगरेशन और बिल्ड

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

CLI फ़्लैग: `--renet-host`, `--renet-join <CODE>`, `--renet-ip <IP:PORT>`, `--renet-name <NAME>`, `--renet-port <PORT>`, `--renet-mode <MODE>`, `--renet-relay <URL>`, `--renet-id <N>`.  
**`VaganteContinue.dll`**, **`NGPlusTrainer` (`dinput8.dll`)** और **`openal32.dll`** के साथ कम्पैटिबल।  
बिल्ड (Visual Studio Build Tools x86, C17/C++17, स्टैटिक लिंक `/MT`): `compile.cmd`.

---

## क्रेडिट और लाइसेंस

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): MIT लाइसेंस ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), अपस्ट्रीम कमिट: [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt))।
