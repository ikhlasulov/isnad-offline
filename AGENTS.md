# Инструкция для ИИ-агентов

Тулчейн и скрипты сборки лежат в соседнем каталоге **`../dev-garage`**
(полный путь: `/var/home/ikhlasulov/Userland/Текст/Проекты/Программирование/dev-garage`).
Не ищите компилятор и Wine в `/tmp/opencode`.

- MinGW-w64, make, Xvfb, xdotool, ffmpeg, zip — в toolbox-контейнере `salaat-dev`;
  скрипты гаража сами перезапускаются в нём.
- Portable Wine — `../dev-garage/wine/bin/wine`.
- Inno Setup 5.5.9 (`ISCC.exe`) — в общем префиксе
  `../dev-garage/wineprefix/drive_c/Inno/ISCC.exe`.
- Инструкция: `../dev-garage/README.md`.

Основные команды:

```bash
../dev-garage/scripts/build.sh .
../dev-garage/scripts/test.sh .
../dev-garage/scripts/smoke.sh .
../dev-garage/scripts/installer.sh .
../dev-garage/scripts/zip.sh .
../dev-garage/scripts/make-release.sh .
../dev-garage/scripts/gui.sh .
```


## Общая база

Модули `json`, `atomic_file`, `text_util` (и `search_text` в quran/isnad)
лежат в `third_party/win32-common/src` и синхронизируются из соседнего
репозитория `../win32-common` командой `python3 ../win32-common/tools/sync_common.py`.
Не редактируйте копии внутри `third_party/win32-common` вручную.
Версия приложения берётся из `VERSION`; `tools/gen_version.py` генерирует
`build/gen/version.h`, `version.rc`, `version.iss` и манифест.
