"""
The languages of the CoD2x language IWD, one table for all scripts (language/ and fonts/).

Must match src/mss32/language.cpp of the repository:
  - the game languages: g_languages order and language_games (font folder, code page, inCoD2xIwd)
  - the CoD2x text languages (loc_textLanguage): language_texts (name, code page, font folder)
"""

import collections

# name        LANG_<NAME> of the .str files
# code_page   Windows code page of its fonts (the bytes the fonts draw)
# font_folder fonts/<folder>/<font> of the original font style, None = the western fonts of the game
# in_iwd      a game language the CoD2x language IWD has (inCoD2xIwd) - english is the base of the IWD, not listed
# text        a CoD2x text language: translated for CoD2x, UTF-8 sources in <repo>/src/translations/<name>
Language = collections.namedtuple("Language", "name code_page font_folder in_iwd text")

LANGUAGES = [
    # Game languages (g_languages) in the order of their index
    Language("english",    "cp1252", None,        False, False),
    Language("french",     "cp1252", None,        True,  False),
    Language("german",     "cp1252", None,        True,  False),
    Language("italian",    "cp1252", None,        True,  False),
    Language("spanish",    "cp1252", None,        True,  False),
    Language("british",    "cp1252", None,        False, False),
    Language("russian",    "cp1251", "russian",   True,  False),
    Language("polish",     "cp1250", "polish",    True,  False),
    Language("korean",     "cp949",  "korean",    False, False),   # EUC-KR, two bytes per character
    Language("taiwanese",  "cp950",  "taiwanese", False, False),   # Big5
    Language("japanese",   "cp932",  "japanese",  False, False),   # Shift-JIS
    Language("chinese",    "cp936",  "chinese",   False, False),   # GBK
    Language("thai",       "cp874",  "thai",      False, False),   # TIS-620
    Language("leet",       "cp1252", None,        False, False),
    Language("czech",      "cp1250", "czech",     True,  False),
    # CoD2x text languages (language_texts)
    Language("hungarian",  "cp1250", "czech",     False, True),    # the czech fonts with ő ű
    Language("portuguese", "cp1252", None,        False, True),    # brazilian portuguese
    Language("croatian",   "cp1250", "czech",     False, True),    # the czech fonts with ć đ
    Language("turkish",    "cp1254", "turkish",   False, True),    # the western fonts with ğ ı İ ş
    Language("dutch",      "cp1252", None,        False, True),
    Language("slovenian",  "cp1250", "czech",     False, True),
    Language("danish",     "cp1252", None,        False, True),
]

BY_NAME = {language.name: language for language in LANGUAGES}
NAMES = [language.name for language in LANGUAGES]
TEXT_LANGUAGES = [language.name for language in LANGUAGES if language.text]

# The languages that have texts in the CoD2x language IWD: english (the base), the game languages it has, the CoD2x
# text languages
IWD_LANGUAGES = [language for language in LANGUAGES if language.name == "english" or language.in_iwd or language.text]
