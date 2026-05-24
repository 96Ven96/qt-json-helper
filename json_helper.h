#pragma once

// std
#include <optional>
#include <type_traits>
#include <utility>

// Qt
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonParseError>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#include <QMetaType>
#include <QDebug>

// Companion template toolkit:
//   https://github.com/96Ven96/cpp-template-toolkit
#include "template_defines.h"

/**
 * @file json_helper.h
 * @brief Lightweight Qt/C++20 helpers for JSON file I/O and type-deduced
 *        JSON-to-object binding.
 *
 * The class provides three building blocks:
 *  - @c jsonFromFile : load a file and parse it into a @c QJsonDocument
 *  - @c saveAsFile   : serialize a callable's @c QJsonObject return value to a file
 *  - @c assignFromJson : type-deduced setter — reads a key from a @c QJsonObject,
 *                        converts it to the right type (deduced from the setter's
 *                        signature), and applies it through an arbitrary callable.
 *
 * Dependencies: this header requires the companion template toolkit for
 * callable introspection (@c FunctionTraitsNs::CallableFn) and the Qt-side
 * conversion helpers (@c ConversionTypesNs::Qt_::toQString).
 */

namespace JsonHelperNs {

    /// @brief Human-readable strings paired with @ref JsonHelper::Error.
    namespace ErrorStr {
        constexpr const char* None              = "None";
        constexpr const char* CannotOpenFile    = "Cannot open file";
        constexpr const char* FileAlreadyExists = "File already exists";
        constexpr const char* ProblemInSaving   = "Problem in saving";
        constexpr const char* ParsingError      = "Parsing error";
    } // namespace ErrorStr

} // namespace JsonHelperNs


// TODO: investigate accepting QAnyStringView for file names on Qt 6.

/**
 * @brief JSON I/O and type-deduced JSON-to-object binding utilities.
 *
 * The class is non-instantiable — all entry points are static templates.
 */
class JsonHelper {
public:

    /// @brief Outcome of file or parsing operations.
    enum class Error {
        None = 0,
        CannotOpenFile,
        FileAlreadyExists,
        ProblemInSaving,
        ParsingError,
    };

    /// @brief Human-readable text for an @ref Error value.
    [[nodiscard]] static constexpr const char* toString(Error err) noexcept {
        namespace Name = JsonHelperNs::ErrorStr;
        switch (err) {
        case Error::None:              return Name::None;
        case Error::CannotOpenFile:    return Name::CannotOpenFile;
        case Error::FileAlreadyExists: return Name::FileAlreadyExists;
        case Error::ProblemInSaving:   return Name::ProblemInSaving;
        case Error::ParsingError:      return Name::ParsingError;
        default:                       return "Unknown";
        }
    }

    /// @brief Generic (error, optional-payload) pair returned by reading APIs.
    template <typename T>
    using ReturnT = std::pair<Error, std::optional<T>>;

    /// @brief Specialization of @c ReturnT used by @ref jsonFromFile.
    using ReadJsDoc = ReturnT<QJsonDocument>;

    // -------------------------------------------------------------------------
    // File I/O
    // -------------------------------------------------------------------------

    /**
     * @brief Serialize a @c QJsonObject (produced by @p makeObjectFn) into
     *        a @c .json file.
     *
     * @tparam ForceOverride If @c true, an existing file is truncated. If
     *                        @c false, the call fails with
     *                        @c Error::FileAlreadyExists.
     * @param fileName   File path. @c ".json" is appended automatically when missing.
     * @param makeObjectFn Callable returning the @c QJsonObject to write.
     * @param args       Arguments forwarded to @p makeObjectFn.
     */
    template <bool ForceOverride, typename MakeObjectFnT, typename... Args>
        requires (std::is_invocable_r_v<QJsonObject, MakeObjectFnT, Args...>)
    [[nodiscard]] static Error saveAsFile(const QString& fileName,
                                           MakeObjectFnT&& makeObjectFn,
                                           Args... args) noexcept
    {
        // File setup — auto-append the .json extension when missing.
        std::optional<QString> correctFileName;
        const QString* fileNameToUse = &fileName;
        if (!fileName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
            correctFileName = fileName + QStringLiteral(".json");
            fileNameToUse = &(*correctFileName);
        }

        QFile file{*fileNameToUse};
        if constexpr (!ForceOverride) {
            if (file.exists()) {
                qWarning() << "File at" << *fileNameToUse << "already exists";
                return Error::FileAlreadyExists;
            }
        }
        if (!file.open(QFile::WriteOnly | QFile::Truncate)) {
            qWarning() << "Problem opening file at:" << *fileNameToUse
                       << "\n\t- Error:" << file.errorString();
            return Error::CannotOpenFile;
        }

        // Build the JSON object via the user-provided factory.
        QJsonObject obj = std::invoke(std::forward<MakeObjectFnT>(makeObjectFn),
                                       std::forward<Args>(args)...);
        QJsonDocument doc{obj};
        QByteArray docBa = doc.toJson();

        // Write — verify the full payload made it to disk.
        const auto writtenLength = file.write(docBa);
        if (writtenLength < static_cast<qint64>(docBa.size())) {
            qWarning() << "Incomplete write at:" << *fileNameToUse
                       << "\n\t- Requested length:" << docBa.size()
                       << "\n\t- Actually written:" << writtenLength;
            return Error::ProblemInSaving;
        }
        return Error::None;
    }

    /**
     * @brief Load and parse a @c .json file into a @c QJsonDocument.
     *
     * @c ".json" is appended automatically when missing.
     * @return @c {Error::None, doc} on success, or a non-@c None error
     *         with an empty optional otherwise.
     */
    [[nodiscard]] static ReadJsDoc jsonFromFile(const QString& fileName) noexcept
    {
        std::optional<QString> correctFileName;
        const QString* fileNameToUse = &fileName;
        if (!fileName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
            correctFileName = fileName + QStringLiteral(".json");
            fileNameToUse = &(*correctFileName);
        }

        QFile file{*fileNameToUse};
        if (!file.open(QFile::ReadOnly | QFile::Text)) {
            qWarning() << "Problem opening file at:" << *fileNameToUse
                       << "\n\t- Error:" << file.errorString();
            return {Error::CannotOpenFile, {}};
        }

        const QByteArray data = file.readAll();
        QJsonParseError parseError;
        QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            qWarning() << "Problem parsing JSON file at:" << *fileNameToUse
                       << "\n\t- Error:" << parseError.errorString()
                       << "\n\t- At offset:" << parseError.offset;
            return {Error::ParsingError, {}};
        }
        return {Error::None, {std::move(doc)}};
    }

    // -------------------------------------------------------------------------
    // Type-deduced JSON-to-object binding
    // -------------------------------------------------------------------------

    /**
     * @brief Read @p Key from @p jsObj, convert it to the target type, optionally
     *        validate it, then apply the value through @p callFn on @p obj.
     *
     * The **target type is deduced from @p callFn's signature** — the first
     * argument after the object reference. This means you write the setter
     * naturally and the helper handles the JSON-to-C++ conversion.
     *
     * @tparam IsOptional When @c true, a missing key returns @c true rather than @c false.
     * @tparam Key        JSON key — typically a @c constexpr @c char array or std::array of char.
     *
     * Supported target types:
     *  - scalars (integral / floating point / @c QString / @c bool / enums)
     *  - @c std::optional<T> — wraps the value if present
     *  - Qt-style containers (@c QList, @c QVector, …) — parsed from a JSON array,
     *    including containers of enums
     *
     * @return @c true on success (or on missing key when @c IsOptional is @c true),
     *         @c false on parse / conversion / validation failure.
     */
    template <bool IsOptional, auto Key, typename Obj, typename CallFn, typename Validator>
    [[nodiscard]] static bool assignFromJson(const QJsonObject& jsObj,
                                              Obj& obj,
                                              CallFn callFn,
                                              Validator validator) noexcept
    {
        namespace StrConv = ConversionTypesNs::Qt_;
        namespace Traits  = FunctionTraitsNs;
        namespace CFn     = FunctionTraitsNs::CallableFn;

        if (!jsObj.contains(StrConv::toQString(Key))) {
            return IsOptional;
        }

        using InputTuple = typename CFn::template input_t<CallFn>;
        using T          = std::decay_t<std::tuple_element_t<0, InputTuple>>;

        QJsonValue val = jsObj[StrConv::toQString(Key)];

        // Container branch — but exclude string-like types, which would otherwise
        // be misinterpreted as char containers.
        if constexpr (!QtConceptNs_::IsStringLike<T>
                      && QtConceptNs_::IsAContainer<T>) {
            if (!val.isArray()) {
                return false;
            }
            QJsonArray arr = val.toArray();

            T setter;
            if constexpr (requires { setter.reserve(std::declval<std::size_t>()); }) {
                setter.reserve(arr.size());
            }

            auto it = std::inserter(setter, setter.end());
            for (const QJsonValue& arrVal : std::as_const(arr)) {
                using ContainedT = typename T::value_type;
                using ConvertT   = std::remove_cvref_t<
                    typename Traits::template get_convert_type_for_possible_enum_t<ContainedT>>;
                QVariant itemVar = arrVal.toVariant();
                if (!itemVar.convert(QMetaType::fromType<ConvertT>())) {
                    return false;
                }

                auto converted = itemVar.value<ConvertT>();

                // Per-element validation.
                if constexpr (!std::is_same_v<Validator, std::nullopt_t>) {
                    static_assert(std::is_invocable_r_v<bool, Validator, decltype(converted)>,
                                  "Invalid validator: must be invocable with the element type and return bool.");
                    if (!std::invoke(validator, converted)) {
                        return false;
                    }
                }

                *it++ = static_cast<ContainedT>(converted);
            }
            std::invoke(callFn, obj, setter);
            return true;
        }
        // Scalar branch.
        else {
            constexpr bool IsOptionalT = Traits::is_std_optional_v<T>;
            using NoOptionalT = std::conditional_t<IsOptionalT,
                                                    typename Traits::template optional_value_t<T>,
                                                    T>;
            using ConvertT = std::remove_cvref_t<
                typename Traits::template get_convert_type_for_possible_enum_t<NoOptionalT>>;

            QVariant valVar = val.toVariant();
            if (!valVar.convert(QMetaType::fromType<ConvertT>())) {
                return false;
            }
            auto valConverted = valVar.value<ConvertT>();

            if constexpr (!std::is_same_v<Validator, std::nullopt_t>) {
                static_assert(std::is_invocable_r_v<bool, Validator, decltype(valConverted)>,
                              "Invalid validator: must be invocable with the value type and return bool.");
                if (!std::invoke(validator, valConverted)) {
                    return false;
                }
            }

            if constexpr (IsOptionalT) {
                std::invoke(callFn, obj, std::optional{static_cast<NoOptionalT>(valConverted)});
            } else {
                std::invoke(callFn, obj, static_cast<NoOptionalT>(valConverted));
            }
            return true;
        }
    }

    /// @brief Convenience overload — same as the validating one, but with no validator.
    template <bool IsOptional, auto Key, typename Obj, typename CallFn>
    [[nodiscard]] static bool assignFromJson(const QJsonObject& jsObj,
                                              Obj& obj,
                                              CallFn callFn) noexcept
    {
        constexpr std::nullopt_t NoValidator = std::nullopt;
        return assignFromJson<IsOptional, Key>(jsObj, obj, callFn, NoValidator);
    }

    JsonHelper() = delete;
};
