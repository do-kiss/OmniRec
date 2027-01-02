#include <cstring>

// libultrahand loads UI_OVERRIDE_PATH/lang/<default_lang>.json before the
// initial GUI. Resolve labels once, before layout and placeholder replacement.
// Owning this map also prevents a second translation of filenames or values.
static std::unordered_map<std::string,std::string> translations;
static bool chinese=false;
static const char *authorName="dokiss";
static void initializeLocale() {
    const auto code=ult::parseValueFromIniSection(ult::ULTRAHAND_CONFIG_INI_PATH,
        ult::ULTRAHAND_PROJECT_NAME,ult::DEFAULT_LANG_STR);
    const auto lang=omniLanguage(code.c_str());
    chinese=lang==1 || lang==2;
    authorName=omniAuthor(lang);
    menuCard::hudLanguage=lang;
    std::unique_lock lock(tsl::gfx::s_translationCacheMutex);
    translations.swap(ult::translationCache);
    if((chinese || lang==0) && translations.empty())
        ult::parseJsonToMap(OMNI_CONFIG_DIR "/lang/"+std::string(lang==0?"en":lang==1?"zh-cn":"zh-tw")+".json",translations);
}
static const char *tr(const char *key) {
    auto it=translations.find(key);
    return it==translations.end() || it->second.empty()?key:it->second.c_str();
}
// Keep the recorder's detailed audio states in diagnostics. The home card
// already lists the audio format and still needs to show waits and errors.
static const char* recorderStatus(const char* status) {
    if(!std::strcmp(status,"Recording · Audio and video") ||
       !std::strcmp(status,"Recording · Video") ||
       !std::strcmp(status,"Recording · Muted")) return tr("Recording now");
    return tr(status);
}
static std::string formatLabel(const char *key,const std::string& value) {
    std::string label=tr(key);
    auto pos=label.find("{n}");
    if(pos==std::string::npos) { label=key; pos=label.find("{n}"); }
    if(pos!=std::string::npos) label.replace(pos,3,value);
    return label;
}
