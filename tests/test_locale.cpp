#include <cassert>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include "hud_language.h"
#include "control.h"
namespace menuCard { unsigned hudLanguage=0; }
namespace tsl::gfx { std::shared_mutex s_translationCacheMutex; }
namespace ult {
std::string code;
constexpr auto ULTRAHAND_CONFIG_INI_PATH="",ULTRAHAND_PROJECT_NAME="",DEFAULT_LANG_STR="";
std::string parseValueFromIniSection(const char*,const char*,const char*) { return code; }
std::unordered_map<std::string,std::string> translationCache;
void parseJsonToMap(const std::string&,decltype(translationCache)&) {}
}
#include "locale.hpp"
int main() {
    unsigned index=0;
    for(auto code:{"en","zh-cn","zh-tw","ja","ko","de","fr","es","it","pt","nl","pl","ru","uk"}) {
        ult::code=code;
        ult::translationCache={{"Count: {n}","[{n}]"},{"Off",""}};
        initializeLocale();
        assert(menuCard::hudLanguage==index++);
        bool isChinese=ult::code=="zh-cn" || ult::code=="zh-tw";
        assert(chinese==isChinese);
        assert(std::string(authorName)==(isChinese?"忘忧":"dokiss"));
        assert(formatLabel("Count: {n}","14")=="[14]");
        translations["Recording now"]="LIVE";
        translations["Recording"]="HEADING";
        translations["Paused"]="PAUSED";
        for(const char* raw:{"Recording · Audio and video","Recording · Video","Recording · Muted"})
            assert(std::string(recorderStatus(raw))=="LIVE");
        assert(std::string(tr("Recording"))=="HEADING");
        assert(std::string(recorderStatus("Paused"))=="PAUSED");
        for(const char* raw:{"Waiting for keyframe","Switching · Waiting for video","Write failed","No frames"})
            assert(std::string(recorderStatus(raw))==raw);
        assert(std::string(tr("Off"))=="Off" && std::string(tr("Ready"))=="Ready");
    }
    assert(!omniLanguage("unknown") && !omniLanguage(""));
    puts("14 locales, Chinese and non-Chinese authors, dynamic labels and English fallback OK");
}
