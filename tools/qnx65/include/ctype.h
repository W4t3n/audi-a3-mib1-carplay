/* SPDX-License-Identifier: GPL-3.0-or-later
 * Cabecera de pega para compilar con qcc65.sh sin el SDK de QNX.
 * Funciones ctype ASCII mínimas (las usa lwIP). */
#ifndef MIB1_QNX_CTYPE_H
#define MIB1_QNX_CTYPE_H

static int isdigit(int c)  { return c >= '0' && c <= '9'; }
static int isxdigit(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static int isspace(int c)  { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
static int isupper(int c)  { return c >= 'A' && c <= 'Z'; }
static int islower(int c)  { return c >= 'a' && c <= 'z'; }
static int isalpha(int c)  { return isupper(c) || islower(c); }
static int isalnum(int c)  { return isalpha(c) || isdigit(c); }
static int isprint(int c)  { return c >= 0x20 && c < 0x7f; }
static int iscntrl(int c)  { return (c >= 0 && c < 0x20) || c == 0x7f; }
static int tolower(int c)  { return isupper(c) ? c - 'A' + 'a' : c; }
static int toupper(int c)  { return islower(c) ? c - 'a' + 'A' : c; }

#endif
