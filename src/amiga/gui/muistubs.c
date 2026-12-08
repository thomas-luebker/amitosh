/*
 *  muistubs.c - out-of-line varargs stubs for muimaster.library
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  These must stay in their own translation unit: when GCC can see that a
 *  stub never calls va_arg it drops the variable arguments at the call site.
 */
#include <exec/types.h>
#include <utility/tagitem.h>
#include <libraries/mui.h>
#include <proto/muimaster.h>

Object *MUI_NewObject(char *classname, ULONG tag1, ...)
{
	return MUI_NewObjectA(classname, (struct TagItem *)&tag1);
}

Object *MUI_MakeObject(LONG type, ...)
{
	return MUI_MakeObjectA(type, (ULONG *)((&type) + 1));
}

LONG MUI_Request(APTR app, APTR win, LONG flags, char *title, char *gadgets, char *format, ...)
{
	return MUI_RequestA(app, win, flags, title, gadgets, format, (APTR)((&format) + 1));
}
