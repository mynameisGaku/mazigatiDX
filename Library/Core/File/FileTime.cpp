// SPDX-License-Identifier: MIT
#include "FileTime.h"

FString FFileTime::ToFileNameString() const
{
	return FString::Printf( "%04d-%02d-%02d_%02d-%02d-%02d", Year, Month, Day, Hour, Minute, Second );
}
