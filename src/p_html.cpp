/* Primitives package */
#include "copyright.h"
#include "config.h"
#include "db.h"
#include "inst.h"
#include "externs.h"
#include "match.h"
#include "interface.h"
#include "params.h"
#include "tune.h"
#include "strutils.h"
#include "interp.h"
#include "cgi.h"
/* The Pueblo tags are built as std::string: each argument can be nearly
 * BUFFER_LEN on its own, so there is no fixed buffer to size. The prims
 * clamp to BUFFER_LEN - 1 before pushing. */
static std::string
p_commandtext(dbref player, const char *command, const char *text)
{
    if (!(FLAG2(player) & F2PUEBLO))
        return std::string();
    return std::string("<a xch_cmd=\"") + command + "\">" + text + "</a>";
}

static std::string
p_playmidi(dbref player, const char *musicurl, long long volume)
{
    if (!(FLAG2(player) & F2PUEBLO))
        return std::string();
    return std::string("<img xch_sound=play href=\"") + musicurl
        + "\" xch_volume=" + std::to_string(volume) + ">";
}

static std::string
p_stopmidi(dbref player)
{
    if (!(FLAG2(player) & F2PUEBLO))
        return std::string();
    return "<img xch_sound=stop device=midi>";
}

void
prim_stopmidi(PRIM_PROTOTYPE)
{
    if (!valid_object(&oper[0]))
        abort_interp("Invalid object argument.");
    CHECKOFLOW(1);
    push(arg, top, p_stopmidi(oper[0].data.objref));
}

void
prim_playmidi(PRIM_PROTOTYPE)
{
    if (oper[0].type != PROG_INTEGER)
        abort_interp("Integer value expected (3)");
    if (oper[1].type != PROG_STRING)
        abort_interp("String value expected (2)");
    if (!valid_object(&oper[2]))
        abort_interp("Invalid object argument (1)");
    CHECKOFLOW(1);
    /* an empty MUF string is a NULL data.string */
    std::string s = p_playmidi(oper[2].data.objref, DoNullInd(oper[1].data.string),
                               (long long) oper[0].data.number);
    if (s.size() > (size_t) BUFFER_LEN - 1)
        s.resize(BUFFER_LEN - 1);
    push(arg, top, std::move(s));
}

void
prim_commandtext(PRIM_PROTOTYPE)
{
    if (oper[0].type != PROG_STRING)
        abort_interp("String argument expected (3)");
    if (oper[1].type != PROG_STRING)
        abort_interp("String argument expected (2)");
    if (!valid_object(&oper[2]))
        abort_interp("Invalid object reference (1)");
    /* an empty MUF string is a NULL data.string */
    std::string s = p_commandtext(oper[2].data.objref, DoNullInd(oper[1].data.string),
                                  DoNullInd(oper[0].data.string));
    if (s.size() > (size_t) BUFFER_LEN - 1)
        s.resize(BUFFER_LEN - 1);
    push(arg, top, std::move(s));
}

void
prim_unescape_url(PRIM_PROTOTYPE)
{
    char buf[BUFFER_LEN];

    if (oper[0].type != PROG_STRING)
        abort_interp("Non-string argument. (1)");
    if (oper[0].data.string) {
        strcpy(buf, oper[0].data.string->data.c_str());
        unescape_url(buf);      /* Found in cgi.c */

        PushString(buf);
    } else {

        PushNullStr;
    }
}

void
prim_escape_url(PRIM_PROTOTYPE)
{
    if (oper[0].type != PROG_STRING)
        abort_interp("Non-string argument. (1)");
    if (oper[0].data.string) {
        /* three bytes out for every byte in: a BUFFER_LEN buffer took
         * any string over a third of that off the end of the stack */
        std::string buf = escape_url(oper[0].data.string->data.c_str()); /* Found in cgi.c */

        PushString(buf.c_str());
    } else {

        PushNullStr;
    }
}
