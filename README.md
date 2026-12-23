# DDRender

DDRender — автономный плеер и видеорендерер демо [DDNet](https://github.com/ddnet/ddnet). Откройте файл `.demo`, выберите игрока или свободную камеру, отметьте границы фрагмента и сохраните его как отдельное демо либо MP4.

[Дорожная карта](docs/ddrender/README.md) · [Архитектура](docs/ddrender/ARCHITECTURE.md) · [Реализация первого этапа](docs/ddrender/PHASE-1.md)

[Отдельная сборка на базе BestClient 3.2 с ключевыми кадрами камеры и экспортом по слоям](bestclient/README.md)

## Запуск в Windows

Распакуйте архив целиком и запустите `DDRender.exe`. Папка `data` и DLL должны остаться рядом с приложением.

- **Демо** открывается по Enter или D. Можно перетащить `.demo` в окно или передать путь первым аргументом.
- **Настройки** открываются по S. Звук предпросмотра и запись звука в видео включаются отдельно.
- В плеере пробел переключает паузу, C возвращает в библиотеку. Клавиши камеры можно переназначить во вкладке «Управление».
- Кнопка «Выход» внизу стартового экрана, Q или Esc открывают подтверждение выхода.
- Для экспорта выберите «Рендер» в библиотеке. Для короткого ролика выделите фрагмент в плеере, сохраните его и включите рендер вырезанного демо.

По умолчанию приложение сохраняет настройки в `%APPDATA%\DDRender\settings_ddrender.cfg`, демо в `demos`, ролики в `videos`. Из профиля DDNet доступны локальные демо, карты и ресурсы в режиме чтения. Если скин отсутствует, плеер использует стандартный. Если нужной карты нет ни в записи, ни на диске, поместите её в каталог `maps` профиля DDRender.

## Сборка Windows x64

Проверено с MSVC, CMake, Ninja, Python 3, Rust и Cargo. Команды рассчитаны на Developer PowerShell с доступом к компилятору x64. Каталог `ddnet-libs` в импорте исходников содержит неполный набор DLL. Для воспроизводимой сборки используйте отдельную копию библиотек с той же ревизией, что и в CI.

```powershell
git clone --no-checkout https://github.com/ddnet/ddnet-libs.git build-deps/ddnet-libs
git -C build-deps/ddnet-libs checkout --detach c0e6703fbcdbe03df2f26875427ec3951ce4ec21
cmake -S . -B build-final -G Ninja -DCMAKE_BUILD_TYPE=Release -DDDNET_LIBS_DIR="$PWD/build-deps/ddnet-libs" -DVIDEORECORDER=ON -DVULKAN=ON -DBUILD_TESTING=ON -DDOWNLOAD_GTEST=ON
cmake --build build-final --target game-client ddrender-tests
ctest --test-dir build-final --no-tests=error --output-on-failure
cmake --build build-final --target package_default
```

Для дополнительного теста с реальной записью задайте `$env:DDRENDER_TEST_DEMO` абсолютным путём к демо со встроенной картой перед запуском CTest. Тест пишет фрагмент в отдельный тестовый каталог. Результат сборки приложения и ZIP-архив находятся в `build-final`.

## Происхождение

Базовый импорт DDNet — `0ff620c`. Версия 20.4 в имени сборки взята из [version.h](src/game/version.h). Сведения об авторах и условиях распространения сохранены в [license.txt](license.txt) и [LICENSE](LICENSE).
