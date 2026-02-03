# calc

CLI-калькулятор на C++ (CMake). Ввод задаётся JSON-строкой, используется библиотека `mathlib` для арифметических операций.

## Build

```bash
cmake -B build
cmake --build build
```

Бинарник появится здесь: build/calc.

## Run

```bash
./build/calc --json '{"op":"add","a":2,"b":3}'
./build/calc '{"op":"fact","a":5}'
```

Примеры JSON:

```json
{"op":"add","a":2,"b":3}
```

```json
{"op":"fact","a":5}
```

Поддерживаемые операции: `add`, `sub`, `mul`, `div`, `pow`, `fact`.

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
