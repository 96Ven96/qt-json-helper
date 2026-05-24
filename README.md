# JsonHelper

A lightweight, type-safe **C++20** + **Qt** utility for reading and
writing JSON files, with a compile-time JSON-to-object binder that
deduces the target type from your setter's signature.

The whole library is **one header**. No build step.

```cpp
struct User {
    QString name;
    int     age    = 0;
    bool    active = false;
};

static constexpr char kName[]   = "name";
static constexpr char kAge[]    = "age";
static constexpr char kActive[] = "active";

User u;
auto [err, docOpt] = JsonHelper::jsonFromFile("user");
if (err == JsonHelper::Error::None) {
    QJsonObject root = docOpt->object();
    JsonHelper::assignFromJson<false, kName>  (root, u, [](User& x, const QString& v){ x.name   = v; });
    JsonHelper::assignFromJson<false, kAge>   (root, u, [](User& x, int v)            { x.age    = v; });
    JsonHelper::assignFromJson<false, kActive>(root, u, [](User& x, bool v)           { x.active = v; });
}
```

---

## Why this exists

Reading JSON in Qt is verbose and brittle:

```cpp
if (root.contains("age")) {
    QJsonValue v = root["age"];
    if (v.isDouble()) {
        user.age = v.toInt();
    } else {
        // log error? skip? abort?
    }
}
// repeat for every field…
```

Three different things are tangled together: **key lookup**, **type
conversion**, and **assignment to a field**. `assignFromJson` collapses
them into a single, declarative line per field, with **type deduction
driven by the setter you provide** — no template arguments to spell out,
no `toInt()` / `toString()` / `toDouble()` boilerplate.

Add optional fields, add validation, add container support, and you've
written the same parsing code five times in five different projects.
This header is that code, factored out once.

---

## API

### `JsonHelper::Error`

```cpp
enum class Error { None, CannotOpenFile, FileAlreadyExists, ProblemInSaving, ParsingError };
```

Use `JsonHelper::toString(err)` for a human-readable label.

### `JsonHelper::jsonFromFile(path)`

```cpp
[[nodiscard]] static ReadJsDoc jsonFromFile(const QString& fileName) noexcept;
```

Loads and parses a `.json` file. The `.json` extension is appended
automatically when missing. Returns:

```cpp
std::pair<Error, std::optional<QJsonDocument>>
```

so structured bindings just work:

```cpp
auto [err, docOpt] = JsonHelper::jsonFromFile("config");
```

### `JsonHelper::saveAsFile<ForceOverride>(path, makeObject, args...)`

```cpp
template <bool ForceOverride, typename MakeObjectFnT, typename... Args>
    requires (std::is_invocable_r_v<QJsonObject, MakeObjectFnT, Args...>)
[[nodiscard]] static Error saveAsFile(const QString& fileName,
                                       MakeObjectFnT&& makeObjectFn,
                                       Args... args) noexcept;
```

Serializes the `QJsonObject` returned by `makeObjectFn(args...)` to a
file. With `ForceOverride = false`, an existing file aborts the call
with `Error::FileAlreadyExists`; with `ForceOverride = true`, the file
is truncated and overwritten.

### `JsonHelper::assignFromJson<IsOptional, Key>(jsObj, obj, callFn[, validator])`

```cpp
template <bool IsOptional, auto Key, typename Obj, typename CallFn>
[[nodiscard]] static bool assignFromJson(const QJsonObject& jsObj,
                                          Obj& obj,
                                          CallFn callFn) noexcept;

template <bool IsOptional, auto Key, typename Obj, typename CallFn, typename Validator>
[[nodiscard]] static bool assignFromJson(const QJsonObject& jsObj,
                                          Obj& obj,
                                          CallFn callFn,
                                          Validator validator) noexcept;
```

- `IsOptional` — when the key is missing: `true` → success, `false` → failure.
- `Key` — JSON key. Must be a `constexpr` string with static storage
  (a `static constexpr char[]` at namespace scope, a `std::array<char,N>`,
  etc.).
- `obj` / `callFn` — the target and the setter applied as
  `callFn(obj, valueFromJson)`. The **target type is deduced from
  `callFn`'s second parameter**.
- `validator` — optional callable `(T) -> bool`. Returning `false`
  rejects the value.

**Supported target types:**

- scalars: integral, floating-point, `QString`, `bool`, enums (converted
  via the enum's underlying type);
- `std::optional<T>` — assigned as `std::optional{value}` if present;
- Qt containers (`QList`, `QVector`, `QSet`, …) — parsed from a JSON
  array, including containers of enums.

---

## End-to-end examples

### 1. Required field with validation

```json
{ "port": 8080 }
```

```cpp
static constexpr char kPort[] = "port";

int port = 0;
bool ok = JsonHelper::assignFromJson<false, kPort>(
    root, port,
    [](int& dst, int v) { dst = v; },
    [](int v)           { return v >= 1 && v <= 65535; });
```

If `port` is missing → `ok == false`. If the value is out of range → `ok == false`.

### 2. Optional field

```cpp
static constexpr char kTimeout[] = "timeout";
int timeout = 30; // default kept if the key isn't there

JsonHelper::assignFromJson<true, kTimeout>(root, timeout,
    [](int& dst, int v) { dst = v; });
```

`<true, kTimeout>` — `IsOptional = true` — a missing key is success.

### 3. Container field (with enum elements)

```json
{ "permissions": [1, 2, 4] }
```

```cpp
enum class Perm : int { Read = 1, Write = 2, Exec = 4 };

static constexpr char kPerms[] = "permissions";

QList<Perm> perms;
JsonHelper::assignFromJson<false, kPerms>(root, perms,
    [](QList<Perm>& dst, const QList<Perm>& v) { dst = v; });
```

Each element is round-tripped through the enum's underlying type via
`QVariant::convert` and reconstructed as a `Perm`.

### 4. Writing a JSON file

```cpp
QJsonObject makeConfig(const QString& name, int version) {
    QJsonObject o;
    o["name"]    = name;
    o["version"] = version;
    return o;
}

auto err = JsonHelper::saveAsFile<true>("config",
                                          &makeConfig,
                                          QStringLiteral("MyApp"),
                                          2);
```

---

## Bug fixes and refactor

This is a cleaned-up release of an internal Qt project file:

- Translated all comments and identifiers from Italian to English.
- Migrated to the namespaces of the companion
  [cpp-template-toolkit](https://github.com/96Ven96/cpp-template-toolkit)
  (`FunctionTraitsNs::CallableFn`, `ConversionTypesNs::Qt_::*`,
  `QtConceptNs_::*`).
- Renamed `saveAsFileImpl` to `saveAsFile` (the legacy `Impl` suffix
  implied a wrapper that never existed).
- Added the missing forward of `makeObjectFn` inside `std::invoke`.
- Defined `ReturnT<T>` locally as a plain `std::pair<Error,
  std::optional<T>>` — removed an unnecessary external dependency.
- Added Doxygen-style documentation on every public entry point.

---

## Requirements

- **Qt 5.15** or **Qt 6.x** — `QFile`, `QJsonDocument`, `QJsonObject`,
  `QString`, `QVariant`.
- **C++20** for concepts and the `requires`-clauses on the binding
  template.
- The companion
  [cpp-template-toolkit](https://github.com/96Ven96/cpp-template-toolkit).
  Drop its headers into your include path; no build step.

---

## Limitations

- Key strings must have **static storage duration** (declare at namespace
  or class scope, not inside a function body) — required because they
  are non-type template parameters.
- The setter passed to `assignFromJson` must accept the value as its
  second argument (the first is the target object). Setters with
  different shapes won't compile.
- JSON arrays of non-Qt containers (e.g. `std::vector`) are not
  supported out of the box — use `QList`, `QVector`, etc.
- Nested objects aren't handled directly — extract them with
  `jsObj["key"].toObject()` and call `assignFromJson` recursively.

---

## License

Released under the [MIT License](LICENSE) — free to use, modify, and
redistribute, including in commercial and closed-source projects.

---

## Contact

- GitHub — [@96Ven96](https://github.com/96Ven96)
- LinkedIn — [Leonardo Rossi](https://www.linkedin.com/in/leonardo-rossi-262641203)
