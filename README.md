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

Режим сервиса (Unix-socket + NDJSON):

```bash
./build/calc --service --socket /tmp/calc.sock
```

В этом режиме приложение:

- поднимает Unix domain socket по пути из `--socket`;
- читает вход построчно как NDJSON (один JSON-запрос на строку);
- возвращает один JSON-ответ на строку;
- поддерживает до `64` одновременных активных клиентских подключений;
- при подключении сверх лимита возвращает `{"ok":false,"error":"busy",...}` и закрывает лишнее подключение;
- при ошибке конкретного запроса отправляет `{"ok":false,...}` и продолжает работу.

`--json` нельзя использовать вместе с `--service`.
Лимит активных клиентов можно переопределить через `CALC_SERVICE_MAX_CLIENTS` (например, `256`).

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

ThreadSanitizer (обязательная проверка на гонки/взаимоблокировки):

```bash
cmake -B build-tsan -DBUILD_TESTING=ON -DCALC_ENABLE_POSTGRES=OFF -DCALC_ENABLE_TSAN=ON
cmake --build build-tsan
ctest --test-dir build-tsan --output-on-failure
```

Если вы запускаете тесты в контейнере и ThreadSanitizer сообщает, что среда не поддерживается, выполняйте
TSAN-проверку на обычном Linux-host (не в ограниченном sandbox-контейнере).
В CI/sandbox режиме service-интеграции с forked child автоматически помечаются как `SKIPPED` под TSAN.

## Install

```bash
sudo cmake --build build --target install
```

## Systemd Service (Linux)

После установки `calc` можно запустить как `systemd`-сервис (`calc.service`):

```bash
sudo useradd --system --create-home --home-dir /var/lib/calc --shell /usr/sbin/nologin calc
sudo cmake --build build --target install
sudo systemctl daemon-reload
sudo systemctl enable calc.service
sudo systemctl start calc.service
```

Управление сервисом:

```bash
sudo systemctl start calc.service
sudo systemctl restart calc.service
sudo systemctl stop calc.service
```

Проверка состояния и логов:

```bash
sudo systemctl status calc.service
sudo journalctl -u calc.service -f
```

По умолчанию unit запускает сервис с сокетом `/run/calc/calc.sock`.

## Acceptance Checklist

- сервис стартует и обслуживает запросы до получения сигнала завершения;
- команды `systemctl start/restart/stop calc.service` работают;
- client-server взаимодействие проверено интеграционными тестами;
- сценарии с 2 клиентами и 256 клиентами (при `CALC_SERVICE_MAX_CLIENTS=256`) проходят;
- проверка ThreadSanitizer выполнена без гонок и deadlock.
