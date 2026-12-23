#include "Platform/SystemError.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"

#include <system_error>

#if defined(_WIN32)
#include <windows.h>

#include <cstddef>
#include <format>
#include <utility>

namespace
{
	/**
	 * Returns a message of the system with a text in the place of its first insert, "%1", as in "%1 is not a valid
	 * Win32 application". A message is asked for without its inserts, because which inserts it has is not known, and
	 * the system leaves them as they are. Only the first is filled in: it is the file that a message about loading a
	 * library or starting a program names.
	 */
	std::string FillFirstInsert(std::string Message, std::string_view Text)
	{
		std::size_t At = Message.find("%1");
		while (At != std::string::npos)
		{
			Message.replace(At, 2, Text);
			At = Message.find("%1", At + Text.size());
		}
		return Message;
	}
}
#endif

std::string FSystemError::Describe(uint32 Error, [[maybe_unused]] std::string_view Subject)
{
#if defined(_WIN32)
	// The text is asked for as UTF-16, because the narrow text would be in the code page of the machine.
	LPWSTR Buffer = nullptr;
	const DWORD Length =
		FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr,
			Error,
			0,
			reinterpret_cast<LPWSTR>(&Buffer),
			0,
			nullptr);
	std::string Message;
	if (Length != 0 && Buffer != nullptr)
	{
		const std::wstring_view Wide(Buffer, Length);
		Message = FUtf8::FromUtf16Mended(std::u16string(Wide.begin(), Wide.end()));
	}
	LocalFree(Buffer);

	const std::size_t End = Message.find_last_not_of(". \t\r\n");
	Message.erase(End == std::string::npos ? 0 : End + 1);
	return Message.empty() ? std::format("error {}", Error) : FillFirstInsert(std::move(Message), Subject);
#else
	return FFileHelper::DescribeError(std::error_code(static_cast<int>(Error), std::generic_category()));
#endif
}
