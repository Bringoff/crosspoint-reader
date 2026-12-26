# Dictionary

Look up words and phrases while reading an EPUB using an offline StarDict dictionary stored on the SD card.

## Supported Format

The reader supports **StarDict** dictionaries. When searching for dictionaries online, look for "StarDict format" or files with `.dict`, `.idx`, and `.ifo` extensions.

A dictionary folder must contain:

- `.idx` — word index (required, **must be uncompressed** — a `.idx.gz` will not work; decompress it on your computer with `gzip -d` first)
- `.dict` or `.dict.dz` — definition data (`.dict.dz` is supported as-is; entries are decompressed on the fly during lookup)
- `.syn` — synonym index (optional; maps alternate spellings and irregular forms to their headword)
- `.ifo` — metadata (optional)

Not supported: dictionaries with 64-bit index offsets (`idxoffsetbits=64` in the `.ifo` — rare, and rejected with an error).

> [!NOTE]  
> If you use .dict.dz and Crosspoint failed to load your dictionary with error message "Not enough memory", try unzipping it.

## Setting Up Dictionaries

1. Copy one or more dictionary folders to `/dictionaries/` on the SD card — one dictionary per folder, e.g. `/dictionaries/webster/webster.idx` + `webster.dict.dz`. Optional language subfolders such as `/dictionaries/fr/larousse/` are also discovered, and a hidden `/.dictionaries/` root works the same way for keeping folders out of the file browser.
2. Lookups search all **enabled** local dictionaries in your chosen priority order without visiting Settings first. Open **Settings → Reader → Dictionaries** (or the **Dictionaries** card on the Web Settings page) to toggle individual dictionaries on/off (tap / short **Confirm**) and reorder them (long-press / hold **Confirm** for **Move Up**, **Move Down**, or **Move to Top**). Settings are saved to `/.crosspoint/dictionaries.json`; newly copied dictionaries are appended enabled by default. Enabled dictionaries inside a `<lang>/` subfolder matching the book's language are prioritized first in their relative configured order.
3. Each dictionary displays its `.ifo` `bookname=` title when present, falling back to its folder name.

The **Dictionaries** setting appears whenever at least one usable dictionary folder exists. Folders containing more than one dictionary (multiple `.idx` stems) are skipped as ambiguous.

## Looking Up Words and Phrases

Two ways to start a lookup while reading:

- Open the reader menu (**Confirm**) and choose **Look Up**.
- Or set **Settings → Controls → Front buttons → Menu long press** to "Dictionary", then hold **Confirm** (~0.4s) on the reading page.

### Selecting Text

**On button-driven devices:**

1. A selection cursor appears on a word. Use **Left/Right** to navigate between words in reading order, and the side **Up/Down** buttons to jump between lines or flip across nearby pages.
2. Press **Confirm** (**Select**) to anchor the start of the selection.
3. **Single word:** Press **Confirm** again immediately (**Look Up**) to look up the highlighted word.
4. **Phrase / multiple words:** Use **Left/Right** or **Up/Down** to extend the highlighted selection across words, lines, or pages. Then press **Confirm** (**Look Up**).
5. Press **Back** at any time to cancel and return to reading.

**On touchscreen devices:**

- Tap or drag the selection handles across words to highlight a word or phrase, then tap **Look Up**.

On the very first lookup with a dictionary (and again whenever the `.idx` or `.syn` source file changes), the reader shows *"Indexing dictionary…"* while it builds small sidecar files next to them — a `.qidx` for the word index, and a `.sidx` when a `.syn` synonym file is present. Each sidecar is rebuilt independently, only when its own source changes. This takes a few seconds for large dictionaries and makes all subsequent lookups fast. The sidecars can be deleted safely at any time — they will simply be rebuilt.

### How Lookup Works

1. **Direct match** — the word or phrase is searched case-insensitively in the dictionary index. Leading and trailing punctuation and whitespace are stripped automatically. Hebrew niqqud and cantillation marks are removed from the search term so pointed text can match unpointed headwords. Basic Arabic vowel marks (U+064B–U+0650, U+0652) and superscript alef (U+0670) are also removed; shaddah, hamza, and maddah remain significant. Multi-word phrases match dictionary entries containing spaces (such as idioms, phrasal verbs, or compound terms). An index may list the same headword more than once (one entry per part of speech, for example); every entry it lists is shown, each labelled with its headword.
2. **Synonyms** — on a miss, if the dictionary ships a `.syn` file, alternate spellings and irregular forms recorded there are resolved to their headword (e.g. `oxen` → `ox`, `colour` → `color`). All the headwords a synonym points at are shown. This step is skipped if the `.sidx` sidecar could not be built (e.g. transient low memory during indexing); the dictionary otherwise stays usable, and the build is retried the next time it is opened.
3. **Lowercase** — the index match ignores case for A–Z only. A word with capitals from the Latin-1, Latin Extended-A, Latin Extended Additional (which holds the accented Vietnamese letters, plus `Ơ` and `Ư`), Greek (U+0386–U+03AB) or Cyrillic (U+0400–U+042F) ranges, e.g. `Über`, `Việt` or `Привет` at the start of a sentence, is retried in lowercase, in the index and then in the synonyms. Capitals outside these ranges are not converted. A Greek word in all capitals keeps a regular sigma at its end (`ΟΔΟΣ` becomes `οδοσ`, not `οδος`), so it may not match.
4. **Inflection & stemming** — still no match: rule-based lemmatization retries common inflected forms for English, French, German, Spanish, Italian, Portuguese, Russian, and Korean. Cyrillic and Hangul scripts are detected automatically even in untagged books; Latin-script languages use the book's language metadata or `<lang>/` folder prefix, falling back to English rules.
5. **Multi-dictionary probing** — the reader probes all enabled dictionaries' indexes without decompressing their data files, skips dictionaries that do not have the word, and loads only the active dictionary's definition into memory.
6. **Not found** — a short popup appears when no enabled local dictionary contains the word. Touchscreen devices return to reading; buttons-only devices return to word selection.

## Saving Words for Anki

While reading a definition, press **Confirm** (buttons-only) or tap **+ Save** in the dictionary bar (touchscreen) to save the current word and active dictionary definition to your curated Anki word list:

- **Pick one specific sense (touchscreen):** long-press **+ Save** (or **Saved**) to open the **Pick Definition** list of parsed senses (for example, noun vs. verb or individual numbered meanings). Tap any single sense to save it immediately, or tap **Save Full Entry** for the complete entry. Picking a sense when that dictionary is already saved replaces its stored text with the chosen sense.
- **Save an exact highlighted excerpt (touchscreen & buttons):** long-press on the definition text (or hold **Confirm** on buttons-only devices) to highlight any range of words, then choose **Save** (instead of **Look Up**) to save that exact passage as the definition.
- **Multiple definitions for the same word:** switch to another dictionary and press **Confirm** / **+ Save** again to append that dictionary's definition to the same card.
- **Instant undo:** pressing **Confirm** / tapping **Saved** again on an already-saved dictionary removes that definition (and drops the card if it was the last definition).
- **Context sentence:** lookups started from a book page automatically capture the surrounding sentence, with the target word bolded in the exported card.
- **On-device review & deletion:** open **Saved Words** from the **Home** screen or the **Reader Menu** to browse saved words, read full entries, or hold **Confirm** / long-press a row to delete a card.
- **Direct SD card export:** `/anki/vocabulary.csv` stays updated automatically for SD card removal, USB Drive, WebDAV, and the Web File Manager. Choose **Basic (Zero Setup)** (2-field `Front`/`Back` plus `GUID`, `Tags`, and auto-created `CrossPoint` deck — imports directly into Anki Desktop, AnkiDroid, and AnkiMobile) or **Structured (Custom)** (10 columns: `GUID`, `Word`, `Headword`, `Sentence`, `Definition`, `Book`, `Author`, `Dictionary`, `Tags`, `Deck`) under **Settings → Reader → Anki CSV Format** *(shown when at least one dictionary is installed or at least one word is saved)*.
- **Wi-Fi Web UI export:** open **File Manager** in the CrossPoint web interface — once at least one word is saved, the **Anki Vocabulary** card shows saved/new counts, lets you switch between **Basic** and **Structured**, and lets you click **Download New (.csv)** (incremental since your last export) or **Download All (.csv)**.

The canonical structured store lives in `/.crosspoint/anki_vocab.jsonl`, separate from the automatic lookup history in `/vocabulary.jsonl`.

## Vocabulary History

Successful lookups started from a book page are appended to `/vocabulary.jsonl` at the root of the SD card. This is separate from `My Clippings.txt`; looking up a word does not create a highlight. Failed lookups are not recorded, and an SD-card write failure does not interrupt the dictionary.

The file uses UTF-8 **JSON Lines**: one JSON object per line, versioned with `"v":1`. Each record has a random `id`, `word` (selected text), `headword` (dictionary match), `definition` (plain text), and `timestamp` (Unix seconds, or `null` when the clock is unavailable). It also includes `title`, `author`, `series`, `series_index`, `chapter`, `page` (1-based chapter page), `spine` (0-based EPUB spine index), and `start_offset` (EPUB source offset, or `null` when unavailable). Missing series information is represented by an empty name and a `null` index. Definitions are limited to 2 KiB, looked-up words and matched headwords to 160 UTF-8 bytes each, and book fields to bounded lengths. The `definition_truncated` boolean indicates whether the definition (but not the word or headword) was shortened; when possible the saved definition ends at a complete line. HTML dictionary definitions are converted to plain text.

Repeated lookups are recorded separately. Positions reflect the reader layout at lookup time and may change when the book is reflowed. The `chapter` title is resolved from the selected word's rendered page, not its exact offset: if two TOC chapter boundaries share a page, the title may refer to the later chapter rather than the one containing the word. Lookups made from inside a dictionary definition are not currently included.

## The Definition Screen

When a word is found, the definition screen shows the matched headword at the top and the definition text below, with a page counter for long definitions. A word that maps to several definitions shows them one after another, each labelled with its headword. Definitions that exceed the remaining size limit are skipped, and later definitions are still considered. If no labelled definition fits, the first definition is shown alone without an extra label.

HTML dictionaries (`sametypesequence=h`) and XDXF dictionaries (`sametypesequence=x`) use the EPUB text-layout engine for supported formatting such as headings, bold, italics, lists, and line breaks. Unrecognized tags keep their text without special formatting. Images and CSS styling are ignored. Definitions that are too large or cannot be parsed or laid out within the available memory fall back to plain text.

A readable `.ifo` file with a missing or empty `sametypesequence` enables the type stored in each entry field. HTML (`h`) and XDXF (`x`) fields use the same formatting support. Text fields are shown as text; binary fields, such as images and sounds, are skipped. Missing, empty, or unreadable `.ifo` files retain plain-text handling.

Inline entries with only empty or binary fields are skipped. If all matching entries are empty, the lookup reports no match.

Definitions are drawn in your reading font. Dictionaries may use IPA symbols (e.g. `ˈ ː ɹ ɪ ʊ`…) as pronunciation guide, which built-in reader fonts do not include, so they are shown as `�`. To see them, install an [SD card font](./sd-card-fonts.md) that covers IPA and select it as the reading font.

- **Left/Right** or side **Up/Down** (short press) — previous / next page; at the start or end of a definition, rolls seamlessly into the previous or next matching dictionary
- **Hold Left/Right** or side **Up/Down** (≥ 0.5 s) — jump directly to the previous / next matching dictionary, skipping remaining pages
- **Touchscreen dictionary bar & swipes** — tapping **`<`** / **`>`** next to `1/N - DictName` (and **+ Save** / **Saved**) always works; body swipes (left/right to jump dictionaries, up/down to scroll pages) and page-zone taps follow **Touch controls while reading** and your tap/swipe gesture settings
- **Confirm** (short press) or tap **+ Save / Saved** — save or remove the current dictionary's full definition in your Anki word list
- **Long press + Save / Saved** (touchscreen) — open the **Pick Definition** list to save one specific sense immediately
- **Hold Confirm** (≥ 0.5 s) or **long press on definition text** (touchscreen, when touch reader controls are enabled) — select words inside the definition to **Look Up** or **Save** the highlighted passage to Anki
- **Back during selection** — cancel selection
- **Back while reading a definition** — return to the previous definition (restoring its dictionary and page). At the first definition, touchscreen devices return to reading; buttons-only devices return to book word selection
- **Long Back while reading a definition** — hold **Back** for at least one second, then release to close all definitions and return directly to reading
- **Long press the header Back arrow** — close all definitions and return directly to reading on touchscreen devices, even when touch reader controls are disabled

During definition word selection, press **Back** to cancel selection first, then hold **Back** or long-press the header Back arrow to leave the lookup chain.

Nested lookups probe across the same enabled local dictionaries. Both formatted and plain-text definitions support selection.
Returning to a previous definition restores its dictionary, page, and selection for the next nested lookup.

The reader keeps up to 16 previous definitions. At this limit, another lookup shows a brief message and leaves the current definition open.
A failed lookup reloads the current definition and keeps its page and selection.

The current definition is released before loading another entry, so two definitions do not need to fit in memory together.
Returning to a previous definition reads it from the SD card again.
If a previous definition cannot be read or its position restored, the definition screen closes. Touchscreen devices return to reading; buttons-only devices return to book word selection.
The screen also closes if a failed forward lookup cannot reload the current definition.


## Where to find dictionaries

> credit to https://github.com/koreader/koreader/wiki/Dictionary-support for the list.

- The [reader.dict](https://www.reader-dict.com) (ex "BoboTiG/ebook-reader-dict") project provides StarDict version of daily dumps of [Wiktionary](https://www.wiktionary.org/) monolingual dictionaries for a variety of languages. It also provides [non-free multilingual](https://www.reader-dict.com) dictionaries.
- The [WikDict](https://www.wikdict.com) project provides free bilingual dictionaries based on [Wiktionary](https://www.wiktionary.org/) for a lot of language pairs. StarDict versions can be [downloaded from here](https://download.wikdict.com/dictionaries/stardict/).
- The [`Vuizur/Wiktionary-Dictionaries`](https://github.com/Vuizur/Wiktionary-Dictionaries) repository contains dictionaries based on [Wiktionary](https://www.wiktionary.org/) from many languages to English, including English-English.
- The [DictInfo](https://www.dictinfo.com/) website provides outdated monolingual dictionaries based on [Wiktionary](https://www.wiktionary.org/).
- The [Firedict site](https://tuxor1337.frama.io/firedict/dictionaries.html) contains a list of freely available dictionaries.
- [wiktionary_stardict](https://xxyzz.github.io/wiktionary_stardict/): update monthly.
- [Fictionaries](https://fictionary.gumroad.com/) provides dictionaries for various speculative fiction books and series.
- [World Factbooks Archive](https://github.com/MilkMp/CIA-World-Factbooks-Archive-1990-2025) provides 36 years of CIA's World Factbook dictionaries in StarDict format.
- [StarDict-Hebrew](https://github.com/Uri-Tauber/StarDict-Hebrew) Hebrew-English StarDict versions of Babylon dictionaries.
