/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file result.h Renderer-neutral result and error types of the World3D backend facade (W04-001). */

#ifndef WORLD3D_BACKEND_RESULT_H
#define WORLD3D_BACKEND_RESULT_H

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace World3D::Backend {

/**
 * Why a backend call failed. The set is stable: callers switch on it to decide
 * whether to retry, fall back to Classic or report a defect, so a new backend
 * maps its own failures onto these six and never extends the enumeration.
 */
enum class ErrorCategory : uint8_t {
	Unavailable, ///< The backend, its GPU API or its device is not present on this system.
	Unsupported, ///< The request is well-formed, but this backend cannot serve it.
	MissingResource, ///< A required resource (media, shader, save-bound asset) was not found.
	DeviceLost, ///< The device or its surface was lost; the caller may re-initialise.
	InvalidData, ///< Caller-supplied data failed validation before the backend acted on it.
	Internal, ///< A defect in the backend itself; neither the caller nor the system is at fault.
};

/** Stable identifier of a category, for logs and debug renderings. */
constexpr std::string_view ErrorCategoryName(ErrorCategory category)
{
	switch (category) {
		case ErrorCategory::Unavailable: return "unavailable";
		case ErrorCategory::Unsupported: return "unsupported";
		case ErrorCategory::MissingResource: return "missing-resource";
		case ErrorCategory::DeviceLost: return "device-lost";
		case ErrorCategory::InvalidData: return "invalid-data";
		case ErrorCategory::Internal: return "internal";
	}
	return "internal";
}

/** What a player can be told about a category, independent of the failing call. */
constexpr std::string_view ErrorCategorySummary(ErrorCategory category)
{
	switch (category) {
		case ErrorCategory::Unavailable: return "The 3D renderer is not available on this system.";
		case ErrorCategory::Unsupported: return "The 3D renderer does not support this request.";
		case ErrorCategory::MissingResource: return "A file the 3D renderer needs is missing.";
		case ErrorCategory::DeviceLost: return "The graphics device was lost.";
		case ErrorCategory::InvalidData: return "The 3D renderer was given data it cannot use.";
		case ErrorCategory::Internal: return "The 3D renderer failed unexpectedly.";
	}
	return "The 3D renderer failed unexpectedly.";
}

/**
 * One failure: a category, the message of the call that failed, and optionally
 * the error that caused it. Neither message nor chain is ever truncated, so a
 * debug rendering shows every layer that was crossed. Copying is cheap: causes
 * are immutable and shared.
 *
 * Wording and localisation are out of scope here (W04-018); messages are
 * developer-facing English written at the failing call.
 */
class Error {
public:
	Error(ErrorCategory category, std::string message) : category(category), message(std::move(message)) {}

	/** An error that a deeper one caused; the cause keeps its own category. */
	Error(ErrorCategory category, std::string message, Error cause) : category(category), message(std::move(message)), cause(std::make_shared<const Error>(std::move(cause))) {}

	ErrorCategory Category() const { return this->category; }
	const std::string &Message() const { return this->message; }

	/** The error that caused this one, or nullptr at the bottom of the chain. */
	const Error *Cause() const { return this->cause.get(); }

	/** How deep the cause chain runs; 1 when this error has no cause. */
	size_t Depth() const
	{
		size_t depth = 1;
		for (const Error *error = this->cause.get(); error != nullptr; error = error->cause.get()) ++depth;
		return depth;
	}

	/**
	 * What to show a player: the category's summary plus the outermost message.
	 * The cause chain is deliberately left out; it belongs in the log.
	 */
	std::string UserMessage() const
	{
		std::string result(ErrorCategorySummary(this->category));
		if (!this->message.empty()) {
			result += ' ';
			result += this->message;
		}
		return result;
	}

	/** Everything, for the log: every category and message from outermost to root. */
	std::string DebugMessage() const
	{
		std::string result;
		for (const Error *error = this; error != nullptr; error = error->cause.get()) {
			if (!result.empty()) result += ": ";
			result += ErrorCategoryName(error->category);
			result += '(';
			result += error->message;
			result += ')';
		}
		return result;
	}

private:
	ErrorCategory category;
	std::string message;
	std::shared_ptr<const Error> cause; ///< Immutable, so copies of an Error share it.
};

/**
 * The outcome of a backend call that yields a value: either that value or one
 * Error. A Result is never empty, and its value is only reachable once the
 * caller has established that it holds one.
 */
template <typename T>
class Result {
public:
	Result(T value) : value_or_error(std::move(value)) {}
	Result(Error error) : value_or_error(std::move(error)) {}

	bool IsOk() const { return std::holds_alternative<T>(this->value_or_error); }
	explicit operator bool() const { return this->IsOk(); }

	/** The value; call only when IsOk(). */
	const T &Value() const { return std::get<T>(this->value_or_error); }
	T &Value() { return std::get<T>(this->value_or_error); }

	/** The error; call only when !IsOk(). */
	const Error &GetError() const { return std::get<Error>(this->value_or_error); }

	/** The value if there is one, otherwise the given fallback. */
	T ValueOr(T fallback) const { return this->IsOk() ? this->Value() : std::move(fallback); }

private:
	std::variant<T, Error> value_or_error;
};

/**
 * The outcome of a backend call that yields nothing: success, or one Error.
 * Every lifecycle call of the facade returns this.
 */
class Status {
public:
	Status() = default;
	Status(Error error) : error(std::move(error)) {}

	bool IsOk() const { return !this->error.has_value(); }
	explicit operator bool() const { return this->IsOk(); }

	/** The error; call only when !IsOk(). */
	const Error &GetError() const { return *this->error; }

	/** Success. */
	static Status Ok() { return Status(); }

private:
	std::optional<Error> error;
};

/** A Status carrying one error, for call sites that read better this way. */
inline Status Failure(ErrorCategory category, std::string message)
{
	return Status(Error(category, std::move(message)));
}

/** A Status carrying one error that a deeper one caused. */
inline Status Failure(ErrorCategory category, std::string message, Error cause)
{
	return Status(Error(category, std::move(message), std::move(cause)));
}

}

#endif /* WORLD3D_BACKEND_RESULT_H */
