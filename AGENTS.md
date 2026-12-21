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


## Интерфейс (после редизайна)

Полные правила — в `IMPORTANT.md`. Кратко:

- Структура: меню → `SysTabControl32` («Чтение», «Поиск») на сером
  `COLOR_BTNFACE` → страницы; тулбара под меню и версии в статусбаре нет.
- «Чтение»: слева `Сборник:` + COMBOBOX, заголовок «Разделы», `Фильтр:` +
  EDIT, счётчик, иерархический `SysTreeView32` (без иконок, фильтр с
  предками); справа шапка раздела с короткой мета-строкой, две кнопки
  разделов фиксированной ширины и `RichEdit`. «Быстрого перехода» и строки
  слоёв на странице нет.
- «Поиск»: одна колонка — запрос, `Язык:` + COMBOBOX, справка; серое
  пустое состояние с `SysLink`-примерами или полноширинный `SysListView32`
  (`Сборник`, `Хадис` right, `Язык`, `Фрагмент`). Состояние — в статусбаре.
- Меню «Сборник» содержит переходы по разделам (`IDM_PREV_SECTION`/
  `IDM_NEXT_SECTION`) и сборникам; «Правка» — «Найти» и «Перейти к хадису…».
- Заголовок окна: `<сборник> — Иснад`; `m_titleFont` не используется.
- Запрещены тулбар, белые панели, `m_pagePanel`, `RGB()`, кастомная
  отрисовка. Smoke-тест запускает Wine с No Theme (winecfg → Desktop
  Integration → No Theme).

## Общая база

Модули `json`, `atomic_file`, `text_util` (и `search_text` в quran/isnad)
лежат в `third_party/win32-common/src` и синхронизируются из соседнего
репозитория `../win32-common` командой `python3 ../win32-common/tools/sync_common.py`.
Не редактируйте копии внутри `third_party/win32-common` вручную.
Версия приложения берётся из `VERSION`; `tools/gen_version.py` генерирует
`build/gen/version.h`, `version.rc`, `version.iss` и манифест.
