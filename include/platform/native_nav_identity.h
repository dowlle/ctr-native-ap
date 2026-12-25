#pragma once
#include <stddef.h>

#define CTR_CT_NAV_UUID_BYTES 16

// Canonical 8-4-4-4-12 text form, terminator included: 32 hex digits and four
// hyphens. The parse accepts this shape and nothing else.
#define CTR_CT_NAV_UUID_TEXT_LEN 36

static int CustomTrackPolicy_HexDigit(unsigned char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return 10 + (c - 'a');
	if (c >= 'A' && c <= 'F')
		return 10 + (c - 'A');
	return -1;
}

// The first four bytes of the LEV SHA-256 are interpreted in digest order.
static inline unsigned int CustomTrackPolicy_NavRevision(const char *levSha)
{
	unsigned int revision = 0;
	for (int i = 0; i < 8; i++)
	{
		int digit = CustomTrackPolicy_HexDigit((unsigned char)levSha[i]);
		if (digit < 0)
			return 0;
		revision = (revision << 4) | (unsigned int)digit;
	}
	return revision != 0 ? revision : 1;
}

// Parse the canonical hyphenated UUID text into 16 bytes. Returns 1 only for a
// completely well-formed value; every malformed shape returns 0 and leaves out
// untouched, which the caller turns into "no NAV3 identity" rather than into a
// refusal of the track. A misconfigured identity must never cost the player the
// race -- it costs the recordings, which is the recoverable half.
static int CustomTrackPolicy_ParseNavUuid(const char *text, unsigned char out[CTR_CT_NAV_UUID_BYTES])
{
	unsigned char bytes[CTR_CT_NAV_UUID_BYTES];
	int           i;
	int           n = 0;

	if (text == NULL || out == NULL)
		return 0;

	for (i = 0; i < CTR_CT_NAV_UUID_TEXT_LEN; i++)
	{
		if (text[i] == '\0')
			return 0; // shorter than the canonical form
	}
	if (text[CTR_CT_NAV_UUID_TEXT_LEN] != '\0')
		return 0; // longer than the canonical form

	for (i = 0; i < CTR_CT_NAV_UUID_TEXT_LEN; i++)
	{
		unsigned char c = (unsigned char)text[i];

		if (i == 8 || i == 13 || i == 18 || i == 23)
		{
			if (c != '-')
				return 0;
			continue;
		}

		if (c == '-')
			return 0; // a hyphen anywhere else is not this shape
		{
			int hi, lo;

			hi = CustomTrackPolicy_HexDigit(c);
			if (hi < 0)
				return 0;
			i++;
			lo = CustomTrackPolicy_HexDigit((unsigned char)text[i]);
			if (lo < 0)
				return 0;
			if (n >= CTR_CT_NAV_UUID_BYTES)
				return 0;
			bytes[n++] = (unsigned char)((hi << 4) | lo);
		}
	}

	if (n != CTR_CT_NAV_UUID_BYTES)
		return 0;

	for (i = 0; i < CTR_CT_NAV_UUID_BYTES; i++)
		out[i] = bytes[i];
	return 1;
}
