# Third-party components and data attribution

## miniz 3.0.2

Zlib-compatible inflate/deflate library by RAD Game Tools / Valve Software and
Rich Geldreich. Used for decompressing embedded zlib `RCDATA` resources.

- Sources: `src/third_party/miniz/` (`miniz.c`, `miniz_tinfl.c`,
  `miniz_tdef.c` and headers).
- License: MIT — see `src/third_party/miniz/LICENSE`.

## Hadith collections

Source: <https://isnad.link/> (application data: `app.isnad.link`).

- Аль-Арба‘уна ан-Нававиййа — 42 хадиса;
- Рийад ас-салихин — 2070 хадисов;
- Сахих аль-Бухари — 3866 хадисов;
- Сахих Муслим — 1356 хадисов;
- Сунан Аби Дауд — 1888 хадисов;
- Сунан ат-Тирмизи — 2252 хадиса;
- Сунан ан-Насаи — 2537 хадисов;
- Сунан Ибн Маджах — 1537 хадисов;
- Сильсиля аль-ахадис ас-сахиха — 205 хадисов.

The texts and translations belong to their respective authors and publishers;
they are included for offline reading with attribution to isnad.link. The
raw JSON exports were normalized into plain Russian and Arabic paragraphs with
the same display sanitization used by the application.

## System components

The application links only Windows system libraries (`COMCTL32`, `GDI32`,
`KERNEL32`, `SHELL32`, `USER32`, `msvcrt`) and uses the system RichEdit
control (`Msftedit.dll` with fallback to `Riched20.dll`). No other third-party
runtime libraries are bundled.
