#include "config.h"

#include "params.h"

#include "db.h"
#include "tune.h"
#include "mpi.h"
#include "externs.h"
#include "props.h"
#include "match.h"
#include "interp.h"
#include "interface.h"
#include "msgparse.h"
#include "cgi.h"

/* This file contains MPI macros to handle Pueblo/Netscape differences. */

extern struct descriptor_data *descriptor_list;

static std::string
commandtext(dbref player, const char *command, const char *text)
{
    if (FLAG2(player) & F2PUEBLO)
        return std::string("<a xch_cmd=\"") + command + "\">" + text + "</a>";
    return text;
}

static std::string
playmidi(dbref player, const char *musicurl, const char *volume)
{
    if (FLAG2(player) & F2PUEBLO)
        return std::string("<img xch_sound=play href=\"") + musicurl + "\" xch_volume=" + volume + ">";
    return "";
}

static std::string
stopmidi(dbref player)
{
    if (FLAG2(player) & F2PUEBLO)
        return "<img xch_sound=stop device=midi>";
    return "";
}

/* Begin MPI stuff here. */

const char *
mfn_command(MFUNARGS)
{
    strcpyn(buf, BUFFER_LEN, commandtext(player, argv[0], argv[1]).c_str());
    return buf;
}

const char *
mfn_playmidi(MFUNARGS)
{
    strcpyn(buf, BUFFER_LEN, playmidi(player, argv[0], argc == 1 ? "60" : argv[1]).c_str());
    return buf;
}

const char *
mfn_stopmidi(MFUNARGS)
{
    strcpyn(buf, BUFFER_LEN, stopmidi(player).c_str());
    return buf;
}
