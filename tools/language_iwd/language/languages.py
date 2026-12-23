"""
The languages of the CoD2x language IWD, one table for all scripts (language/ and fonts/).

Must match src/mss32/language.cpp of the repository:
  - the game languages: g_languages order and language_games (code page, inCoD2xIwd)
  - the CoD2x text languages (loc_textLanguage): language_texts (name, code page)

The translations of every language but english are UTF-8 .str files in <repo>/src/translations/<name>
(TRANSLATION_LANGUAGES): the texts of the official localized versions of the game for the game languages, the CoD2x
translations for the CoD2x text languages.
"""

import collections

# name        LANG_<NAME> of the .str files
# code_page   Windows code page of its fonts (the bytes the fonts draw)
# in_iwd      a game language the CoD2x language IWD has (inCoD2xIwd) - english is the base of the IWD, not listed
# text        a CoD2x text language: a language the game does not have, translated for CoD2x
Language = collections.namedtuple("Language", "name code_page in_iwd text")

LANGUAGES = [
    # Game languages (g_languages) in the order of their index
    Language("english",    "cp1252", False, False),
    Language("french",     "cp1252", True,  False),
    Language("german",     "cp1252", True,  False),
    Language("italian",    "cp1252", True,  False),
    Language("spanish",    "cp1252", True,  False),
    Language("british",    "cp1252", False, False),
    Language("russian",    "cp1251", True,  False),
    Language("polish",     "cp1250", True,  False),
    Language("korean",     "cp949",  False, False),   # EUC-KR, two bytes per character
    Language("taiwanese",  "cp950",  False, False),   # Big5
    Language("japanese",   "cp932",  False, False),   # Shift-JIS
    Language("chinese",    "cp936",  False, False),   # GBK
    Language("thai",       "cp874",  False, False),   # TIS-620
    Language("leet",       "cp1252", False, False),
    Language("czech",      "cp1250", True,  False),
    # CoD2x text languages (language_texts)
    Language("hungarian",  "cp1250", False, True),
    Language("portuguese", "cp1252", False, True),    # brazilian portuguese
    Language("croatian",   "cp1250", False, True),
    Language("turkish",    "cp1254", False, True),
    Language("dutch",      "cp1252", False, True),
    Language("slovenian",  "cp1250", False, True),
    Language("danish",     "cp1252", False, True),
]

BY_NAME = {language.name: language for language in LANGUAGES}
NAMES = [language.name for language in LANGUAGES]
# The languages with a translation in <repo>/src/translations/<name>, in the order of LANGUAGES
TRANSLATION_LANGUAGES = [language.name for language in LANGUAGES if language.in_iwd or language.text]

# The languages that have texts in the CoD2x language IWD: english (the base), the game languages it has, the CoD2x
# text languages
IWD_LANGUAGES = [language for language in LANGUAGES if language.name == "english" or language.in_iwd or language.text]

# The names of the game modes in menu.str and mpui.str: english in every language of the IWD, whatever the translations
# have (merge_str.py)
GAMETYPE_NAMES = ["DEATHMATCH", "TEAM_DEATHMATCH", "CAPTURE_THE_FLAG", "HEADQUARTERS", "SEARCH_AND_DESTROY"]


def is_gametype_name(file, reference):
    """True if the reference of the .str file ("localizedstrings/menu.str") is the name of a game mode."""
    return file in ("localizedstrings/menu.str", "localizedstrings/mpui.str") and reference in GAMETYPE_NAMES
