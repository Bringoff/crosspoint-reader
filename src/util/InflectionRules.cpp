#include "InflectionRules.h"

#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace InflectionRules {
namespace {

constexpr uint8_t constLen(const char* s) {
  uint8_t n = 0;
  while (s[n] != '\0') n++;
  return n;
}

struct Rule {
  const char* from;
  const char* to;
  uint8_t fromLen;
  constexpr Rule(const char* f, const char* t) : from(f), to(t), fromLen(constLen(f)) {}
};

// Suffix rules match raw UTF-8 bytes; continuation bytes are 0x80-0xBF so
// neither ASCII letters nor UTF-8 lead bytes can split a multi-byte character.
// clang-format off
constexpr Rule kFrenchRules[] = {
    // Plurals & feminines
    {"aux", "al"}, {"x", ""}, {"s", ""},
    {"e", ""}, {"es", ""},
    {"elle", "eau"}, {"elles", "eau"},
    {"euse", "eux"}, {"euses", "eux"}, {"euse", "eur"}, {"euses", "eur"},
    {"trice", "teur"}, {"trices", "teur"},
    {"ère", "er"}, {"ères", "er"},
    {"ve", "f"}, {"ves", "f"},
    {"lle", "l"}, {"lles", "l"},
    {"nne", "n"}, {"nnes", "n"},
    {"sse", "s"}, {"sses", "s"},
    {"tte", "t"}, {"ttes", "t"},
    {"che", "c"}, {"ches", "c"},
    {"gue", "g"}, {"gues", "g"},
    // -er conjugation & stem changes
    {"e", "er"}, {"es", "er"}, {"ons", "er"}, {"ez", "er"}, {"ent", "er"},
    {"ais", "er"}, {"ait", "er"}, {"aient", "er"}, {"ions", "er"}, {"iez", "er"},
    {"erai", "er"}, {"eras", "er"}, {"era", "er"}, {"erons", "er"}, {"erez", "er"}, {"eront", "er"},
    {"erais", "er"}, {"erait", "er"}, {"erions", "er"}, {"eriez", "er"}, {"eraient", "er"},
    {"ai", "er"}, {"as", "er"}, {"a", "er"}, {"âmes", "er"}, {"âtes", "er"}, {"èrent", "er"}, {"ât", "er"},
    {"asse", "er"}, {"asses", "er"}, {"assent", "er"}, {"assions", "er"}, {"assiez", "er"},
    {"é", "er"}, {"ée", "er"}, {"és", "er"}, {"ées", "er"}, {"ant", "er"},
    {"geons", "ger"}, {"geais", "ger"}, {"geait", "ger"}, {"geaient", "ger"}, {"geant", "ger"}, {"gea", "ger"},
    {"çons", "cer"}, {"çais", "cer"}, {"çait", "cer"}, {"çaient", "cer"}, {"çant", "cer"}, {"ça", "cer"},
    {"elle", "eler"}, {"elles", "eler"}, {"ellent", "eler"},
    {"ette", "eter"}, {"ettes", "eter"}, {"ettent", "eter"},
    {"ète", "eter"}, {"ètes", "eter"}, {"ètent", "eter"},
    {"ète", "éter"}, {"ètes", "éter"}, {"ètent", "éter"},
    {"ère", "érer"}, {"ères", "érer"}, {"èrent", "érer"},
    {"ève", "ever"}, {"èves", "ever"}, {"èvent", "ever"},
    {"oie", "oyer"}, {"oies", "oyer"}, {"oient", "oyer"},
    // -ir conjugation
    {"is", "ir"}, {"it", "ir"}, {"issons", "ir"}, {"issez", "ir"}, {"issent", "ir"},
    {"issais", "ir"}, {"issait", "ir"}, {"issaient", "ir"}, {"issions", "ir"}, {"issiez", "ir"}, {"issant", "ir"},
    {"irai", "ir"}, {"iras", "ir"}, {"ira", "ir"}, {"irons", "ir"}, {"irez", "ir"}, {"iront", "ir"},
    {"irais", "ir"}, {"irait", "ir"}, {"irions", "ir"}, {"iriez", "ir"}, {"iraient", "ir"},
    {"irent", "ir"}, {"îmes", "ir"}, {"îtes", "ir"}, {"i", "ir"}, {"ie", "ir"}, {"ies", "ir"},
    // -re / -eindre / -aindre / -oindre / -aître / -uire
    {"ds", "dre"}, {"d", "dre"},
    {"ons", "re"}, {"ez", "re"}, {"ent", "re"},
    {"ais", "re"}, {"ait", "re"}, {"aient", "re"}, {"ions", "re"}, {"iez", "re"},
    {"rai", "re"}, {"ras", "re"}, {"ra", "re"}, {"rons", "re"}, {"rez", "re"}, {"ront", "re"},
    {"rais", "re"}, {"rait", "re"}, {"raient", "re"}, {"irent", "re"},
    {"u", "re"}, {"ue", "re"}, {"us", "re"}, {"ues", "re"}, {"ant", "re"},
    {"eins", "eindre"}, {"eint", "eindre"}, {"eignons", "eindre"}, {"eignez", "eindre"}, {"eignent", "eindre"},
    {"eignais", "eindre"}, {"eignait", "eindre"}, {"eignaient", "eindre"}, {"eignit", "eindre"}, {"eignant", "eindre"},
    {"ains", "aindre"}, {"aint", "aindre"}, {"aignons", "aindre"}, {"aignez", "aindre"}, {"aignent", "aindre"},
    {"aignais", "aindre"}, {"aignait", "aindre"}, {"aignaient", "aindre"}, {"aignit", "aindre"}, {"aignant", "aindre"},
    {"oins", "oindre"}, {"oint", "oindre"}, {"oignons", "oindre"}, {"oignez", "oindre"}, {"oignent", "oindre"},
    {"oignais", "oindre"}, {"oignait", "oindre"}, {"oignaient", "oindre"}, {"oignit", "oindre"}, {"oignant", "oindre"},
    {"aît", "aître"}, {"aissons", "aître"}, {"aissez", "aître"}, {"aissent", "aître"},
    {"aissais", "aître"}, {"aissait", "aître"}, {"aissaient", "aître"}, {"aissant", "aître"},
    {"uis", "uire"}, {"duit", "duire"}, {"truit", "truire"}, {"cuit", "cuire"},
    {"uisons", "uire"}, {"uisez", "uire"}, {"uisent", "uire"}, {"uisais", "uire"},
    {"uisait", "uire"}, {"uisaient", "uire"}, {"uisit", "uire"}, {"uisant", "uire"},
    {"ement", ""},
};
constexpr uint8_t FRENCH_MAX_SUFFIX = 9;

constexpr Rule kGermanRules[] = {
    // Verb conjugations & participles -> -en / -n
    {"test", "en"}, {"tet", "en"}, {"ten", "en"}, {"te", "en"},
    {"etest", "en"}, {"etet", "en"}, {"eten", "en"}, {"ete", "en"},
    {"end", "en"}, {"ende", "en"}, {"enden", "en"}, {"ender", "en"}, {"endes", "en"},
    {"est", "en"}, {"et", "en"}, {"st", "en"}, {"t", "en"}, {"e", "en"},
    {"te", "n"}, {"ten", "n"}, {"t", "n"},
    // Noun plurals, genitive/dative, adjective declensions, comparatives
    {"innen", "in"}, {"nen", ""}, {"ern", ""}, {"en", ""}, {"er", ""}, {"es", ""},
    {"em", ""}, {"e", ""}, {"n", ""}, {"s", ""},
    {"sten", ""}, {"ste", ""}, {"ster", ""}, {"stes", ""}, {"stem", ""},
    {"ere", ""}, {"eren", ""}, {"erer", ""}, {"eres", ""}, {"erem", ""},
};
constexpr uint8_t GERMAN_MAX_SUFFIX = 5;

constexpr Rule kSpanishRules[] = {
    // Plurals & feminines
    {"ces", "z"}, {"es", ""}, {"s", ""},
    {"as", "o"}, {"os", "o"}, {"a", "o"},
    {"ísima", "o"}, {"ísimo", "o"}, {"ísimas", "o"}, {"ísimos", "o"},
    {"mente", ""},
    // -ar verbs
    {"ábamos", "ar"}, {"abais", "ar"}, {"aban", "ar"}, {"abas", "ar"}, {"aba", "ar"},
    {"aremos", "ar"}, {"aréis", "ar"}, {"arán", "ar"}, {"arás", "ar"}, {"ará", "ar"}, {"aré", "ar"},
    {"aríamos", "ar"}, {"arían", "ar"}, {"arías", "ar"}, {"aría", "ar"},
    {"asteis", "ar"}, {"aron", "ar"}, {"aste", "ar"}, {"amos", "ar"}, {"áis", "ar"},
    {"ando", "ar"}, {"ado", "ar"}, {"ada", "ar"}, {"ados", "ar"}, {"adas", "ar"},
    {"ara", "ar"}, {"aran", "ar"}, {"aras", "ar"}, {"ase", "ar"}, {"asen", "ar"},
    {"an", "ar"}, {"as", "ar"}, {"a", "ar"}, {"ó", "ar"}, {"é", "ar"}, {"o", "ar"},
    {"e", "ar"}, {"es", "ar"}, {"en", "ar"}, {"emos", "ar"},
    // -er / -ir verbs
    {"íamos", "er"}, {"íais", "er"}, {"ían", "er"}, {"ías", "er"}, {"ía", "er"},
    {"íamos", "ir"}, {"íais", "ir"}, {"ían", "ir"}, {"ías", "ir"}, {"ía", "ir"},
    {"ieron", "er"}, {"ieron", "ir"}, {"isteis", "er"}, {"isteis", "ir"},
    {"iste", "er"}, {"iste", "ir"}, {"imos", "ir"}, {"emos", "er"},
    {"iendo", "er"}, {"iendo", "ir"}, {"ido", "er"}, {"ido", "ir"},
    {"ida", "er"}, {"ida", "ir"}, {"idos", "er"}, {"idos", "ir"}, {"idas", "er"}, {"idas", "ir"},
    {"iera", "er"}, {"iera", "ir"}, {"ieran", "er"}, {"ieran", "ir"},
    {"erán", "er"}, {"erá", "er"}, {"eré", "er"}, {"irán", "ir"}, {"irá", "ir"}, {"iré", "ir"},
    {"en", "er"}, {"es", "er"}, {"e", "er"}, {"o", "er"},
    {"en", "ir"}, {"es", "ir"}, {"e", "ir"}, {"o", "ir"},
    {"ió", "er"}, {"ió", "ir"}, {"í", "er"}, {"í", "ir"},
};
constexpr uint8_t SPANISH_MAX_SUFFIX = 9;

constexpr Rule kItalianRules[] = {
    // Plurals & feminines
    {"chi", "co"}, {"che", "ca"}, {"ghi", "go"}, {"ghe", "ga"},
    {"i", "o"}, {"e", "a"}, {"i", "e"}, {"a", "o"},
    {"mente", ""},
    // -are verbs
    {"avamo", "are"}, {"avate", "are"}, {"avano", "are"}, {"avi", "are"}, {"ava", "are"}, {"avo", "are"},
    {"eremo", "are"}, {"erete", "are"}, {"eranno", "are"}, {"erai", "are"}, {"erà", "are"}, {"erò", "are"},
    {"erebbe", "are"}, {"erebbero", "are"}, {"erei", "are"},
    {"arono", "are"}, {"aste", "are"}, {"asti", "are"}, {"ammo", "are"}, {"ò", "are"},
    {"ando", "are"}, {"ato", "are"}, {"ata", "are"}, {"ati", "are"}, {"ate", "are"},
    {"iamo", "are"}, {"ate", "are"}, {"ano", "are"}, {"a", "are"}, {"i", "are"}, {"o", "are"},
    // -ere / -ire verbs
    {"evamo", "ere"}, {"evano", "ere"}, {"eva", "ere"}, {"evo", "ere"}, {"evi", "ere"},
    {"ivamo", "ire"}, {"ivano", "ire"}, {"iva", "ire"}, {"ivo", "ire"}, {"ivi", "ire"},
    {"endo", "ere"}, {"endo", "ire"},
    {"uto", "ere"}, {"uta", "ere"}, {"uti", "ere"}, {"ute", "ere"},
    {"ito", "ire"}, {"ita", "ire"}, {"iti", "ire"}, {"ite", "ire"},
    {"iscono", "ire"}, {"isce", "ire"}, {"isci", "ire"}, {"isco", "ire"},
    {"iamo", "ere"}, {"iamo", "ire"}, {"ete", "ere"}, {"ite", "ire"},
    {"ono", "ere"}, {"ono", "ire"}, {"e", "ere"}, {"e", "ire"}, {"o", "ere"}, {"o", "ire"},
};
constexpr uint8_t ITALIAN_MAX_SUFFIX = 8;

constexpr Rule kPortugueseRules[] = {
    // Plurals & feminines
    {"ões", "ão"}, {"ães", "ão"}, {"ãos", "ão"},
    {"eis", "el"}, {"ais", "al"}, {"óis", "ol"}, {"is", "il"},
    {"es", ""}, {"s", ""},
    {"as", "o"}, {"os", "o"}, {"a", "o"},
    {"mente", ""},
    // -ar / -er / -ir verbs
    {"ávamos", "ar"}, {"avam", "ar"}, {"avas", "ar"}, {"ava", "ar"},
    {"aremos", "ar"}, {"arão", "ar"}, {"ará", "ar"}, {"arei", "ar"},
    {"ariam", "ar"}, {"aria", "ar"}, {"aram", "ar"}, {"aste", "ar"}, {"ou", "ar"},
    {"ando", "ar"}, {"ado", "ar"}, {"ada", "ar"}, {"ados", "ar"}, {"adas", "ar"},
    {"amos", "ar"}, {"am", "ar"}, {"as", "ar"}, {"a", "ar"}, {"o", "ar"}, {"ei", "ar"},
    {"íamos", "er"}, {"íamos", "ir"}, {"iam", "er"}, {"iam", "ir"}, {"ia", "er"}, {"ia", "ir"},
    {"eram", "er"}, {"iram", "ir"}, {"eu", "er"}, {"iu", "ir"},
    {"endo", "er"}, {"indo", "ir"},
    {"ido", "er"}, {"ido", "ir"}, {"ida", "er"}, {"ida", "ir"}, {"idos", "er"}, {"idos", "ir"},
    {"emos", "er"}, {"imos", "ir"}, {"em", "er"}, {"em", "ir"}, {"e", "er"}, {"e", "ir"},
    {"o", "er"}, {"o", "ir"},
};
constexpr uint8_t PORTUGUESE_MAX_SUFFIX = 8;

// Russian UTF-8 Cyrillic inflection suffixes (2 bytes per Cyrillic letter).
constexpr Rule kRussianRules[] = {
    // Adjective declensions -> -ый / -ий / -ой
    {"ого", "ый"}, {"ого", "ой"}, {"его", "ий"},
    {"ому", "ый"}, {"ому", "ой"}, {"ему", "ий"},
    {"ыми", "ый"}, {"ими", "ий"},
    {"ых", "ый"}, {"их", "ий"},
    {"ым", "ый"}, {"им", "ий"},
    {"ую", "ый"}, {"юю", "ий"},
    {"ой", "ый"}, {"ей", "ий"},
    {"ые", "ый"}, {"ие", "ий"},
    {"ая", "ый"}, {"яя", "ий"}, {"ое", "ый"}, {"ее", "ий"},
    // Verb conjugations & participles -> -ть / -ать / -ить / -еть
    {"етесь", "ться"}, {"итесь", "иться"}, {"ются", "ться"}, {"ятся", "иться"},
    {"аться", "ать"}, {"иться", "ить"}, {"ться", "ть"},
    {"аешь", "ать"}, {"ает", "ать"}, {"аем", "ать"}, {"аете", "ать"}, {"ают", "ать"},
    {"ишь", "ить"}, {"ит", "ить"}, {"им", "ить"}, {"ите", "ить"}, {"ят", "ить"}, {"ат", "ить"},
    {"ешь", "ать"}, {"ет", "ать"}, {"ем", "ать"}, {"ете", "ать"}, {"ют", "ать"}, {"ут", "ть"},
    {"еть", "еть"}, {"ал", "ать"}, {"ала", "ать"}, {"ало", "ать"}, {"али", "ать"},
    {"ил", "ить"}, {"ила", "ить"}, {"ило", "ить"}, {"или", "ить"},
    {"ел", "еть"}, {"ела", "еть"}, {"ело", "еть"}, {"ели", "еть"},
    {"л", "ть"}, {"ла", "ть"}, {"ло", "ть"}, {"ли", "ть"},
    {"ю", "ть"}, {"у", "ть"}, {"я", "ть"},
    // Noun case endings -> bare stem / -а / -я / -о / -е / -ь
    {"ами", ""}, {"ями", ""}, {"ами", "а"}, {"ями", "я"},
    {"ах", ""}, {"ях", ""}, {"ах", "а"}, {"ях", "я"},
    {"ам", ""}, {"ям", ""}, {"ам", "а"}, {"ям", "я"},
    {"ов", ""}, {"ев", ""}, {"ёв", ""},
    {"ом", ""}, {"ем", ""}, {"ом", "о"}, {"ем", "е"},
    {"ой", "а"}, {"ей", "я"}, {"ою", "а"}, {"ею", "я"},
    {"ей", "ь"}, {"ям", "ь"}, {"ях", "ь"},
    {"ии", "ия"}, {"ию", "ия"}, {"ий", "ия"}, {"ии", "ие"},
    {"ы", ""}, {"и", ""}, {"ы", "а"}, {"и", "а"}, {"и", "я"}, {"и", "ь"},
    {"а", ""}, {"я", ""}, {"у", ""}, {"у", "а"}, {"ю", "я"}, {"е", ""}, {"е", "а"}, {"е", "я"}, {"е", "о"},
};
constexpr uint8_t RUSSIAN_MAX_SUFFIX = 10;

constexpr const char* kFrenchElisions[] = {"l", "d",  "j",     "n",      "m",      "t",     "s",
                                           "c", "qu", "jusqu", "lorsqu", "puisqu", "quoiqu"};
constexpr const char* kItalianElisions[] = {"l", "d", "un", "dell", "all", "dall", "nell", "sull", "quest", "quell"};
constexpr const char* kSpanishEnclitics[] = {"nos", "se", "me", "te", "lo", "la", "le", "os"};

// Korean particles, copula, and predicate endings sorted longest-codepoint-first
// in flash so no heap sort is needed at lookup time.
// `after`: 0 any stem, 1 consonant final only, 2 open vowel only, 3 vowel or ㄹ.
struct KoSuffix {
  const char* text;
  uint8_t after;
  uint8_t bytes;
  uint8_t chars;
  constexpr KoSuffix(const char* t, uint8_t a, uint8_t c) : text(t), after(a), bytes(constLen(t)), chars(c) {}
};

constexpr KoSuffix kKoParticles[] = {
    {"에서부터", 0, 4}, {"으로부터", 1, 4}, {"에게는", 0, 3}, {"에게서", 0, 3}, {"한테서", 0, 3},
    {"로부터", 3, 3},   {"으로서", 1, 3},   {"으로써", 1, 3}, {"께서는", 0, 3}, {"에서는", 0, 3},
    {"에서도", 0, 3},   {"까지는", 0, 3},   {"까지도", 0, 3}, {"부터는", 0, 3}, {"보다는", 0, 3},
    {"이라도", 1, 3},   {"이나마", 1, 3},   {"으로는", 1, 3}, {"들에게", 0, 3},
    {"로서", 3, 2},     {"로써", 3, 2},     {"께서", 0, 2},   {"에서", 0, 2},   {"에게", 0, 2},
    {"한테", 0, 2},     {"까지", 0, 2},     {"부터", 0, 2},   {"처럼", 0, 2},   {"같이", 0, 2},
    {"보다", 0, 2},     {"마다", 0, 2},     {"조차", 0, 2},   {"마저", 0, 2},   {"밖에", 0, 2},
    {"라도", 2, 2},     {"이나", 1, 2},     {"이랑", 1, 2},   {"하고", 0, 2},   {"으로", 1, 2},
    {"로는", 3, 2},     {"에는", 0, 2},     {"에도", 0, 2},   {"들이", 0, 2},   {"들은", 0, 2},
    {"들을", 0, 2},     {"들의", 0, 2},     {"들도", 0, 2},
    {"랑", 2, 1},       {"로", 3, 1},       {"에", 0, 1},     {"께", 0, 1},     {"은", 1, 1},
    {"는", 2, 1},       {"이", 1, 1},       {"가", 2, 1},     {"을", 1, 1},     {"를", 2, 1},
    {"과", 1, 1},       {"와", 2, 1},       {"의", 0, 1},     {"도", 0, 1},     {"만", 0, 1},
    {"나", 2, 1},       {"요", 0, 1},       {"들", 0, 1},
};

constexpr KoSuffix kKoCopula[] = {
    {"이었습니다", 1, 5},
    {"였습니다", 2, 4},   {"이었어요", 1, 4},
    {"였어요", 2, 3},     {"이었다", 1, 3},   {"이에요", 1, 3}, {"입니다", 0, 3}, {"입니까", 0, 3},
    {"이세요", 1, 3},     {"이시다", 1, 3},   {"이라서", 1, 3}, {"이라고", 1, 3}, {"이지만", 1, 3},
    {"인데요", 0, 3},     {"이니까", 1, 3},   {"이야", 1, 2},
    {"였다", 2, 2},       {"예요", 2, 2},     {"라서", 2, 2},   {"라고", 2, 2},   {"지만", 2, 2},
    {"인데", 0, 2},       {"이면", 1, 2},     {"이고", 1, 2},   {"이다", 1, 2},   {"이지", 1, 2},
    {"이죠", 1, 2},
    {"야", 2, 1},         {"인", 0, 1},       {"죠", 2, 1},
};

constexpr KoSuffix kKoEndings[] = {
    {"었었습니다", 0, 5},
    {"는답니다", 0, 4},   {"으십시오", 1, 4},
    {"습니다", 1, 3},     {"습니까", 1, 3},   {"습시다", 1, 3}, {"답니다", 0, 3}, {"는다고", 0, 3},
    {"는데요", 0, 3},     {"은데요", 1, 3},   {"자마자", 0, 3}, {"으세요", 1, 3}, {"십시오", 2, 3},
    {"으시오", 1, 3},     {"으면서", 1, 3},   {"으니까", 1, 3}, {"으려고", 1, 3}, {"으려면", 1, 3},
    {"는군요", 0, 3},     {"잖아요", 0, 3},   {"거든요", 0, 3}, {"을게요", 1, 3}, {"을래요", 1, 3},
    {"을까요", 1, 3},     {"을수록", 1, 3},   {"을지도", 1, 3},
    {"다고", 0, 2},       {"냐고", 0, 2},     {"자고", 0, 2},   {"는다", 1, 2},   {"는데", 0, 2},
    {"은데", 1, 2},       {"지요", 0, 2},     {"지만", 0, 2},   {"네요", 0, 2},   {"군요", 0, 2},
    {"구나", 0, 2},       {"고요", 0, 2},     {"고서", 0, 2},   {"게요", 0, 2},   {"도록", 0, 2},
    {"거나", 0, 2},       {"든지", 0, 2},     {"다가", 0, 2},   {"기에", 0, 2},   {"기로", 0, 2},
    {"기도", 0, 2},       {"기는", 0, 2},     {"기를", 0, 2},   {"기가", 0, 2},   {"세요", 2, 2},
    {"시오", 2, 2},       {"면서", 2, 2},     {"으며", 1, 2},   {"으면", 1, 2},   {"니까", 2, 2},
    {"으니", 1, 2},       {"으러", 1, 2},     {"려고", 2, 2},   {"려면", 2, 2},   {"던데", 0, 2},
    {"더니", 0, 2},       {"는지", 0, 2},     {"은지", 1, 2},   {"는가", 0, 2},   {"은가", 1, 2},
    {"잖아", 0, 2},       {"거든", 0, 2},     {"을게", 1, 2},   {"을래", 1, 2},   {"을까", 1, 2},
    {"을지", 1, 2},
    {"다", 0, 1},         {"죠", 0, 1},       {"지", 0, 1},     {"네", 0, 1},     {"군", 0, 1},
    {"고", 0, 1},         {"게", 0, 1},       {"기", 0, 1},     {"냐", 0, 1},     {"니", 0, 1},
    {"자", 0, 1},         {"며", 2, 1},       {"면", 2, 1},     {"러", 2, 1},     {"던", 0, 1},
    {"는", 0, 1},         {"은", 1, 1},       {"을", 1, 1},     {"음", 1, 1},
};

struct KoJamoEnding {
  int finalConsonant;
  const char* rest;
};

constexpr KoJamoEnding kKoJamoEndings[] = {
    {17, "니다"}, {17, "니까"}, {17, "시다"}, {8, "게요"},  {8, "게"},   {8, "래요"}, {8, "래"},
    {8, "까요"},  {8, "까"},    {8, "수록"},  {8, "지도"},  {8, "지"},   {4, "데요"}, {4, "데"},
    {4, "지"},    {4, "가"},    {4, "다고"},  {4, "다"},    {4, ""},     {8, ""},     {16, ""},
};

constexpr const char* kKoAfterVowel[] = {"요", "서", "도", "야", "야지", "라", "다가", "줘", "주세요", ""};
// clang-format on

bool endsWith(const std::string& word, const char* suffix, const size_t suffixLen) {
  return word.size() > suffixLen && word.compare(word.size() - suffixLen, suffixLen, suffix) == 0;
}

bool foldUnicodeLower(const std::string& in, std::string& out) {
  out.clear();
  out.reserve(in.size());
  bool changed = false;
  const auto* p = reinterpret_cast<const unsigned char*>(in.c_str());
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(&p);
    const uint32_t lower = utf8ToLower(cp);
    changed = changed || lower != cp;
    utf8AppendCodepoint(lower, out);
  }
  return changed;
}

void addVariant(const std::string& surface, std::string candidate, std::vector<std::string>& out,
                const size_t cap = MAX_VARIANTS) {
  if (out.size() >= cap || candidate.empty() || candidate == surface) return;
  if (std::find(out.begin(), out.end(), candidate) != out.end()) return;
  out.push_back(std::move(candidate));
}

bool stripElision(const std::string& word, const char* const* clitics, const size_t count, std::string& out) {
  size_t apostrophe = std::string::npos;
  size_t afterApostrophe = 0;
  for (size_t i = 0; i < word.size(); i++) {
    if (word[i] == '\'') {
      apostrophe = i;
      afterApostrophe = i + 1;
      break;
    }
    if (i + 2 < word.size() && static_cast<unsigned char>(word[i]) == 0xE2 &&
        static_cast<unsigned char>(word[i + 1]) == 0x80 && static_cast<unsigned char>(word[i + 2]) == 0x99) {
      apostrophe = i;
      afterApostrophe = i + 3;
      break;
    }
  }
  if (apostrophe == std::string::npos || apostrophe == 0 || afterApostrophe >= word.size()) return false;

  for (size_t i = 0; i < count; i++) {
    const size_t len = strlen(clitics[i]);
    if (apostrophe == len && word.compare(0, len, clitics[i]) == 0) {
      out = word.substr(afterApostrophe);
      return true;
    }
  }
  return false;
}

void addRuleVariants(const Rule* rules, const size_t ruleCount, const uint8_t maxSuffix, const std::string& surface,
                     const std::string& word, std::vector<std::string>& out) {
  for (int len = maxSuffix; len >= 1; len--) {
    for (size_t i = 0; i < ruleCount && out.size() < MAX_VARIANTS; i++) {
      const Rule& rule = rules[i];
      if (rule.fromLen != len || !endsWith(word, rule.from, rule.fromLen)) continue;
      addVariant(surface, word.substr(0, word.size() - rule.fromLen) + rule.to, out);
    }
  }
}

void addEnglishVariants(const std::string& surface, const std::string& word, std::vector<std::string>& out) {
  const size_t n = word.size();
  const auto add = [&](std::string v) { addVariant(surface, std::move(v), out); };
  const auto ends = [&word, n](const char* suffix) {
    const size_t len = strlen(suffix);
    return n > len && word.compare(n - len, len, suffix) == 0;
  };
  const auto isVowel = [](const char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; };
  const auto endsCvc = [&isVowel](const std::string& stem) {
    const size_t len = stem.size();
    if (len < 3) return false;
    const char last = stem[len - 1];
    return !isVowel(last) && last != 'w' && last != 'x' && last != 'y' && isVowel(stem[len - 2]) &&
           !isVowel(stem[len - 3]);
  };

  if (ends("'s")) add(word.substr(0, n - 2));
  if (ends("\xE2\x80\x99s")) add(word.substr(0, n - 4));
  if (ends("ies")) add(word.substr(0, n - 3) + "y");
  if (ends("ied")) add(word.substr(0, n - 3) + "y");
  if (ends("es")) add(word.substr(0, n - 2));
  if (ends("s")) add(word.substr(0, n - 1));
  if (ends("ed")) {
    std::string stem = word.substr(0, n - 2);
    if (endsCvc(stem)) add(stem + "e");
    add(std::move(stem));
    add(word.substr(0, n - 1));
    if (n >= 4 && word[n - 3] == word[n - 4]) add(word.substr(0, n - 3));
  }
  if (ends("ing")) {
    std::string stem = word.substr(0, n - 3);
    if (endsCvc(stem)) add(stem + "e");
    add(stem);
    add(std::move(stem) + "e");
    if (n >= 5 && word[n - 4] == word[n - 5]) add(word.substr(0, n - 4));
  }
  if (ends("ier")) add(word.substr(0, n - 3) + "y");
  if (ends("iest")) add(word.substr(0, n - 4) + "y");
}

bool removeGermanUmlaut(const std::string& word, std::string& out) {
  out.clear();
  out.reserve(word.size());
  bool changed = false;
  const auto* p = reinterpret_cast<const unsigned char*>(word.c_str());
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(&p);
    if (cp == 0x00E4) {
      out.push_back('a');
      changed = true;
    } else if (cp == 0x00F6) {
      out.push_back('o');
      changed = true;
    } else if (cp == 0x00FC) {
      out.push_back('u');
      changed = true;
    } else {
      utf8AppendCodepoint(cp, out);
    }
  }
  return changed;
}

void addGermanVariants(const std::string& surface, const std::string& word, std::vector<std::string>& out) {
  // Past participles with ge- prefix: gemacht -> machen, gelesen -> lesen.
  if (word.size() > 4 && word.compare(0, 2, "ge") == 0) {
    const std::string unprefixed = word.substr(2);
    if (endsWith(unprefixed, "et", 2)) {
      addVariant(surface, unprefixed.substr(0, unprefixed.size() - 2) + "en", out);
    } else if (endsWith(unprefixed, "t", 1)) {
      addVariant(surface, unprefixed.substr(0, unprefixed.size() - 1) + "en", out);
    } else if (endsWith(unprefixed, "en", 2)) {
      addVariant(surface, unprefixed, out);
    }
  }

  addRuleVariants(kGermanRules, sizeof(kGermanRules) / sizeof(kGermanRules[0]), GERMAN_MAX_SUFFIX, surface, word, out);

  // Umlaut plurals & comparatives (Häuser -> Haus, größer -> groß).
  std::string plain;
  if (out.size() < MAX_VARIANTS && removeGermanUmlaut(word, plain)) {
    addRuleVariants(kGermanRules, sizeof(kGermanRules) / sizeof(kGermanRules[0]), GERMAN_MAX_SUFFIX, surface, plain,
                    out);
    addVariant(surface, plain, out);
  }
}

void addSpanishVariants(const std::string& surface, const std::string& word, std::vector<std::string>& out) {
  // Strip trailing enclitic pronouns attached to infinitives/gerunds (decirme -> decir, haciéndolo -> haciendo).
  for (const char* enclitic : kSpanishEnclitics) {
    const size_t len = strlen(enclitic);
    if (word.size() > len + 3 && endsWith(word, enclitic, len)) {
      const std::string stripped = word.substr(0, word.size() - len);
      addVariant(surface, stripped, out);
      if (endsWith(stripped, "ando", 4)) addVariant(surface, stripped.substr(0, stripped.size() - 4) + "ar", out);
      if (endsWith(stripped, "iendo", 5)) {
        addVariant(surface, stripped.substr(0, stripped.size() - 5) + "er", out);
        addVariant(surface, stripped.substr(0, stripped.size() - 5) + "ir", out);
      }
      break;
    }
  }
  addRuleVariants(kSpanishRules, sizeof(kSpanishRules) / sizeof(kSpanishRules[0]), SPANISH_MAX_SUFFIX, surface, word,
                  out);
}

// ── Korean Hangul syllable decomposition ─────────────────────────────────────
namespace ko {

// Fixed-capacity BMP codepoint buffer on the stack: avoids pulling
// std::basic_string<char32_t> into Flash and eliminates per-suffix heap churn.
struct Word {
  static constexpr size_t MAX_LEN = 32;
  uint16_t data[MAX_LEN] = {};
  uint8_t len = 0;

  bool empty() const { return len == 0; }
  size_t size() const { return len; }
  uint16_t front() const { return data[0]; }
  uint16_t back() const { return data[len - 1]; }
  uint16_t& back() { return data[len - 1]; }
  uint16_t operator[](const size_t i) const { return data[i]; }
  void push_back(const uint16_t c) {
    if (len < MAX_LEN) data[len++] = c;
  }
  Word prefix(const size_t n) const {
    Word w;
    w.len = static_cast<uint8_t>(n < len ? n : len);
    for (size_t i = 0; i < w.len; ++i) w.data[i] = data[i];
    return w;
  }
  bool endsWith(const Word& suffix) const {
    if (len <= suffix.len) return false;
    const size_t off = len - suffix.len;
    for (size_t i = 0; i < suffix.len; ++i) {
      if (data[off + i] != suffix.data[i]) return false;
    }
    return true;
  }
  bool suffixEquals(const Word& suffix) const {
    if (len < suffix.len) return false;
    const size_t off = len - suffix.len;
    for (size_t i = 0; i < suffix.len; ++i) {
      if (data[off + i] != suffix.data[i]) return false;
    }
    return true;
  }
};

constexpr uint16_t kBase = 0xAC00;
constexpr uint16_t kLast = 0xD7A3;
enum : int {
  A = 0,
  AE = 1,
  EO = 4,
  E = 5,
  YEO = 6,
  O = 8,
  WA = 9,
  WAE = 10,
  OE = 11,
  U = 13,
  WO = 14,
  EU = 18,
  I = 20
};
enum : int { NONE = 0, F_N = 4, F_D = 7, F_L = 8, F_M = 16, F_B = 17, F_S = 19, F_SS = 20, F_H = 27 };
enum : int { I_L = 5, I_NG = 11, I_H = 18 };

bool isHangulSyllable(const uint16_t c) { return c >= kBase && c <= kLast; }
int initialOf(const uint16_t c) { return static_cast<int>((c - kBase) / 588); }
int vowelOf(const uint16_t c) { return static_cast<int>(((c - kBase) % 588) / 28); }
int finalOf(const uint16_t c) { return static_cast<int>((c - kBase) % 28); }
uint16_t compose(const int l, const int v, const int t) { return static_cast<uint16_t>(kBase + (l * 21 + v) * 28 + t); }
uint16_t withFinal(const uint16_t c, const int t) { return compose(initialOf(c), vowelOf(c), t); }

Word decode(const char* s) {
  Word out;
  const auto* p = reinterpret_cast<const unsigned char*>(s);
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(&p);
    if (cp == 0) break;
    if (cp > 0xFFFF || out.len >= Word::MAX_LEN) return {};
    out.push_back(static_cast<uint16_t>(cp));
  }
  return out;
}

std::string encode(const Word& w) {
  std::string out;
  out.reserve(w.size() * 3);
  for (size_t i = 0; i < w.size(); ++i) utf8AppendCodepoint(static_cast<uint32_t>(w[i]), out);
  return out;
}

struct Collector {
  const std::string& surface;
  std::vector<std::string>& list;
  void add(const Word& w) {
    if (list.size() >= MAX_KOREAN_VARIANTS || w.empty()) return;
    addVariant(surface, encode(w), list, MAX_KOREAN_VARIANTS);
  }
  bool full() const { return list.size() >= MAX_KOREAN_VARIANTS; }
};

void addPredicate(Collector& out, const Word& stem, int depth);

void addContracted(Collector& out, const Word& before, const uint16_t c, const int depth) {
  if (!isHangulSyllable(c) || finalOf(c) != NONE) return;
  const int v = vowelOf(c);
  const int l = initialOf(c);
  const auto stemWith = [&](const uint16_t last) {
    Word s = before;
    s.push_back(last);
    addPredicate(out, s, depth);
  };
  switch (v) {
    case A:
      stemWith(c);
      stemWith(compose(l, EU, NONE));
      if (l == I_L && !before.empty() && isHangulSyllable(before.back()) && finalOf(before.back()) == F_L) {
        Word s = before;
        s.back() = withFinal(s.back(), NONE);
        s.push_back(compose(I_L, EU, NONE));
        addPredicate(out, s, depth);
      }
      break;
    case EO:
      stemWith(c);
      stemWith(compose(l, EU, NONE));
      if (l == I_L && !before.empty() && isHangulSyllable(before.back()) && finalOf(before.back()) == F_L) {
        Word s = before;
        s.back() = withFinal(s.back(), NONE);
        s.push_back(compose(I_L, EU, NONE));
        addPredicate(out, s, depth);
      }
      break;
    case WA:
      stemWith(compose(l, O, NONE));
      if (l == I_NG && !before.empty() && isHangulSyllable(before.back())) {
        Word s = before;
        s.back() = withFinal(s.back(), F_B);
        addPredicate(out, s, depth);
      }
      break;
    case WO:
      stemWith(compose(l, U, NONE));
      if (l == I_NG && !before.empty() && isHangulSyllable(before.back())) {
        Word s = before;
        s.back() = withFinal(s.back(), F_B);
        addPredicate(out, s, depth);
      }
      break;
    case WAE:
      stemWith(compose(l, OE, NONE));
      break;
    case YEO:
      stemWith(compose(l, I, NONE));
      break;
    case AE:
      if (l == I_H) stemWith(compose(I_H, A, NONE));
      stemWith(c);
      stemWith(compose(l, EO, F_H));
      stemWith(compose(l, A, F_H));
      break;
    case E:
      stemWith(c);
      break;
    default:
      break;
  }
}

void addPredicate(Collector& out, const Word& stem, const int depth) {
  if (stem.empty() || out.full() || depth > 3 || !isHangulSyllable(stem.back())) return;
  {
    Word dict = stem;
    dict.push_back(0xB2E4);  // '다'
    out.add(dict);
  }
  const uint16_t last = stem.back();
  const Word before = stem.prefix(stem.size() - 1);
  if (last == 0xACA0 /* 겠 */ || last == 0xC2DC /* 시 */) addPredicate(out, before, depth + 1);
  if (last == 0xC5C8 /* 었 */ || last == 0xC558 /* 았 */ || last == 0xC600 /* 였 */) {
    addPredicate(out, before, depth + 1);
  } else if (finalOf(last) == F_SS) {
    addContracted(out, before, withFinal(last, NONE), depth + 1);
  }
  if (last == 0xD558 /* 하 */ && stem.size() > 1) out.add(before);
}

bool finalAllows(const uint16_t c, const uint8_t after) {
  if (!isHangulSyllable(c)) return after == 0;
  const int t = finalOf(c);
  switch (after) {
    case 1:
      return t != NONE;
    case 2:
      return t == NONE;
    case 3:
      return t == NONE || t == F_L;
    default:
      return true;
  }
}

void addSuffixed(Collector& out, const Word& w, const KoSuffix* table, const size_t count, const bool predicate) {
  const std::string& surface = out.surface;
  for (size_t i = 0; i < count && !out.full(); i++) {
    const KoSuffix& entry = table[i];
    if (entry.chars >= w.size() || entry.bytes >= surface.size()) continue;
    if (surface.compare(surface.size() - entry.bytes, entry.bytes, entry.text) != 0) continue;
    const Word stem = w.prefix(w.size() - entry.chars);
    if (!finalAllows(stem.back(), entry.after)) continue;
    if (predicate) {
      addPredicate(out, stem, 0);
      const Word suffix = decode(entry.text);
      const int opening = !suffix.empty() && isHangulSyllable(suffix.front()) ? initialOf(suffix.front()) : -1;
      if (isHangulSyllable(stem.back()) && finalOf(stem.back()) == NONE &&
          (opening == 2 || opening == 7 || opening == 9)) {
        Word dropped = stem;
        dropped.back() = withFinal(dropped.back(), F_L);
        addPredicate(out, dropped, 0);
      }
    } else {
      out.add(stem);
    }
  }
}

void addVowelForms(Collector& out, const Word& w) {
  for (const char* tail : kKoAfterVowel) {
    const Word t = decode(tail);
    if (!t.empty() && !w.endsWith(t)) continue;
    const size_t rLen = w.size() - t.size();
    if (rLen == 0) continue;
    const uint16_t c = w[rLen - 1];
    Word before = w.prefix(rLen - 1);
    if ((c == 0xC5B4 /* 어 */ || c == 0xC544 /* 아 */ || c == 0xC5EC /* 여 */) && rLen > 1) {
      addPredicate(out, before, 0);
      if (isHangulSyllable(before.back())) {
        const uint16_t savedBack = before.back();
        if (finalOf(savedBack) == F_L) {
          before.back() = withFinal(savedBack, F_D);
          addPredicate(out, before, 0);
          before.back() = savedBack;
        }
        if (finalOf(savedBack) == NONE) {
          before.back() = withFinal(savedBack, F_S);
          addPredicate(out, before, 0);
          before.back() = savedBack;
        }
      }
    }
    addContracted(out, before, c, 0);
    if (out.full()) return;
  }
}

void addJamoStem(Collector& out, const Word& w) {
  for (const auto& e : kKoJamoEndings) {
    const Word rest = decode(e.rest);
    if (w.size() < rest.size() + 1) continue;
    if (!rest.empty() && !w.suffixEquals(rest)) continue;
    const size_t at = w.size() - rest.size() - 1;
    const uint16_t c = w[at];
    if (!isHangulSyllable(c) || finalOf(c) != e.finalConsonant) continue;
    Word stem = w.prefix(at);
    const uint16_t open = withFinal(c, NONE);
    stem.push_back(open);
    addPredicate(out, stem, 0);
    stem.back() = withFinal(open, F_L);
    addPredicate(out, stem, 0);
    if (vowelOf(open) == U && initialOf(open) == I_NG && at > 0) {
      Word s = w.prefix(at);
      s.back() = withFinal(s.back(), F_B);
      addPredicate(out, s, 0);
    }
    if (vowelOf(open) == EO || vowelOf(open) == A) {
      stem.back() = withFinal(open, F_H);
      addPredicate(out, stem, 0);
    }
    if (out.full()) return;
  }
}

void addKoreanVariants(const std::string& word, std::vector<std::string>& out) {
  if (word.size() > 128) return;
  const Word w = decode(word.c_str());
  if (w.empty() || !isHangulSyllable(w.back())) return;
  out.reserve(MAX_KOREAN_VARIANTS);
  Collector collector{word, out};
  addSuffixed(collector, w, kKoParticles, sizeof(kKoParticles) / sizeof(kKoParticles[0]), false);
  addSuffixed(collector, w, kKoCopula, sizeof(kKoCopula) / sizeof(kKoCopula[0]), false);
  addSuffixed(collector, w, kKoEndings, sizeof(kKoEndings) / sizeof(kKoEndings[0]), true);
  addVowelForms(collector, w);
  addJamoStem(collector, w);
  addPredicate(collector, w, 1);
}

}  // namespace ko

bool extractPrimaryTag(const char* code, char* out, const size_t outSize) {
  if (!code || code[0] == '\0' || outSize < 2) return false;
  while (*code == ' ' || *code == '\t') code++;
  size_t len = 0;
  while (code[len] != '\0' && code[len] != '-' && code[len] != '_' && code[len] != '/' && code[len] != ' ') {
    if (len + 1 >= outSize) return false;
    out[len] = static_cast<char>(std::tolower(static_cast<unsigned char>(code[len])));
    len++;
  }
  out[len] = '\0';
  return len >= 2;
}

}  // namespace

Language languageFromCode(const char* code) {
  char tag[8];
  if (!extractPrimaryTag(code, tag, sizeof(tag))) return Language::Generic;
  if (strcmp(tag, "fr") == 0 || strcmp(tag, "fra") == 0 || strcmp(tag, "fre") == 0) return Language::French;
  if (strcmp(tag, "de") == 0 || strcmp(tag, "deu") == 0 || strcmp(tag, "ger") == 0) return Language::German;
  if (strcmp(tag, "es") == 0 || strcmp(tag, "spa") == 0) return Language::Spanish;
  if (strcmp(tag, "it") == 0 || strcmp(tag, "ita") == 0) return Language::Italian;
  if (strcmp(tag, "pt") == 0 || strcmp(tag, "por") == 0) return Language::Portuguese;
  if (strcmp(tag, "ru") == 0 || strcmp(tag, "rus") == 0) return Language::Russian;
  if (strcmp(tag, "ko") == 0 || strcmp(tag, "kor") == 0) return Language::Korean;
  return Language::Generic;
}

Language resolveLanguage(const char* bookLanguage, const char* folderName, const std::string& word) {
  // Script-unambiguous detection works even in untagged TXT/EPUB books.
  const auto* p = reinterpret_cast<const unsigned char*>(word.c_str());
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(&p);
    if (utf8IsHangul(cp)) return Language::Korean;
    if ((cp >= 0x0400 && cp <= 0x04FF) || (cp >= 0x0500 && cp <= 0x052F)) return Language::Russian;
  }

  const Language fromBook = languageFromCode(bookLanguage);
  if (fromBook != Language::Generic) return fromBook;

  if (folderName && folderName[0] != '\0') {
    const char* slash = strchr(folderName, '/');
    if (slash && slash > folderName) {
      const Language fromFolder = languageFromCode(folderName);
      if (fromFolder != Language::Generic) return fromFolder;
    }
  }
  return Language::Generic;
}

void variants(const Language language, const std::string& word, std::vector<std::string>& out) {
  out.clear();
  // Cap non-English multi-rule expansion so huge selections cannot allocate up to
  // 24 copies of a kilobyte-sized string; English keeps the caller's heap-guarded path.
  if (word.empty() || (language != Language::Generic && word.size() > 128)) return;

  if (language == Language::Korean) {
    ko::addKoreanVariants(word, out);
    return;
  }

  out.reserve(MAX_VARIANTS);
  std::string base = word;
  std::string folded;
  if (foldUnicodeLower(base, folded)) {
    addVariant(word, folded, out);
    base = folded;
  }

  if (language == Language::French) {
    std::string elided;
    if (stripElision(base, kFrenchElisions, sizeof(kFrenchElisions) / sizeof(kFrenchElisions[0]), elided)) {
      addVariant(word, elided, out);
      base = elided;
    }
  } else if (language == Language::Italian) {
    std::string elided;
    if (stripElision(base, kItalianElisions, sizeof(kItalianElisions) / sizeof(kItalianElisions[0]), elided)) {
      addVariant(word, elided, out);
      base = elided;
    }
  }

  switch (language) {
    case Language::Generic:
      addEnglishVariants(word, base, out);
      break;
    case Language::French:
      addRuleVariants(kFrenchRules, sizeof(kFrenchRules) / sizeof(kFrenchRules[0]), FRENCH_MAX_SUFFIX, word, base, out);
      break;
    case Language::German:
      addGermanVariants(word, base, out);
      break;
    case Language::Spanish:
      addSpanishVariants(word, base, out);
      break;
    case Language::Italian:
      addRuleVariants(kItalianRules, sizeof(kItalianRules) / sizeof(kItalianRules[0]), ITALIAN_MAX_SUFFIX, word, base,
                      out);
      break;
    case Language::Portuguese:
      addRuleVariants(kPortugueseRules, sizeof(kPortugueseRules) / sizeof(kPortugueseRules[0]), PORTUGUESE_MAX_SUFFIX,
                      word, base, out);
      break;
    case Language::Russian:
      addRuleVariants(kRussianRules, sizeof(kRussianRules) / sizeof(kRussianRules[0]), RUSSIAN_MAX_SUFFIX, word, base,
                      out);
      break;
    case Language::Korean:
      break;
  }
}

}  // namespace InflectionRules
