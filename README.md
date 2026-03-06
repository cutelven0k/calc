# calc

CLI-калькулятор на C++ (CMake). Ввод задаётся JSON-строкой, используется библиотека `mathlib` для арифметических операций.

## Build

Опция CMake `CALC_ENABLE_POSTGRES` управляет поддержкой PostgreSQL (по умолчанию `ON`).
Для режима с PostgreSQL должна быть установлена библиотека `libpq` и заголовки.

```bash
cmake -B build
cmake --build build
```

Отключить PostgreSQL можно так:

```bash
cmake -B build -DCALC_ENABLE_POSTGRES=OFF
cmake --build build
```

Бинарник появится здесь: build/calc.

## Run

```bash
./build/calc --json '{"op":"add","a":2,"b":3}'
./build/calc '{"op":"fact","a":5}'
```

Если приложение собрано с поддержкой PostgreSQL, для включения персистентного хранения нужно задать
переменную окружения `CALC_PG_CONNINFO` с libpq-строкой подключения.
При старте приложение создаст таблицу `calc_results` при отсутствии и прогреет кеш из БД.
Если `CALC_PG_CONNINFO` задана, но PostgreSQL недоступен (или поддержка PostgreSQL отключена при сборке),
приложение вернёт JSON-ошибку `db_*` (например, `db_disabled`, `db_connection`, `db_query`, `db_schema`, `db_result`, `db_decode`).

Примеры JSON:

```json
{"op":"add","a":2,"b":3}
```

```json
{"op":"fact","a":5}
```

Поддерживаемые операции: `add`, `sub`, `mul`, `div`, `pow`, `fact`.

## Exit codes

- `0` — успех
- `1` — ошибка входных данных/аргументов
- `2` — математическая ошибка
- `3` — внутренняя ошибка
- `4` — ошибка PostgreSQL/хранилища

## Tests

```bash
cmake -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build
```

## Install

```bash
sudo cmake --build build --target install
```
