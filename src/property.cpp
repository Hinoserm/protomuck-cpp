#include "copyright.h"
#include "config.h"
#include "params.h"

#include "db.h"
#include "tune.h"
#include "mpi.h"
#include "props.h"
#include "externs.h"
#include "interface.h"
#include "nan.h"
#include <string>

#ifdef COMPRESS
#ifdef ARCHAIC_DATABASES
extern const char *old_uncompress(const char *);
#endif
#endif /* COMPRESS */

#define alloc_compressed(x) alloc_string(x)


/* property.c
   A whole new lachesis mod.
   Adds property manipulation routines to TinyMUCK.   */

/* Completely rewritten by darkfox and Foxen, for propdirs and other things */

#define fltostr(x,y) (sprintf(x, "%.15g", y) ? x : x)

/* A writable copy of a property name, which the propdir code cuts up in
 * place. It was a strcpy into a BUFFER_LEN array, and a MUF string can be
 * BUFFER_LEN long: a name that size goes to the heap, and every other
 * stays on the stack as before, as these run for every property access. */
class PropNameCopy {
    char sbuf[BUFFER_LEN];
    std::string big;
    char *p;

  public:
    explicit PropNameCopy(const char *s) {
        size_t n = strlen(s);

        if (n < sizeof(sbuf)) {
            memcpy(sbuf, s, n + 1);
            p = sbuf;
        } else {
            big = s;
            p = big.data();
        }
    }
    /* p may point into this object's own sbuf: no copies */
    PropNameCopy(const PropNameCopy &) = delete;
    PropNameCopy &operator=(const PropNameCopy &) = delete;
    char *data() { return p; }
};

void
set_property_nofetch(dbref object, const char *pname, PData * dat, bool pure)
{
    char *buf;
    char *n;
    PropPtr p;

    /* Make sure that we are passed a valid property name */
    if (!pname)
        return;

    while (*pname == PROPDIR_DELIMITER)
        pname++;

    PropNameCopy name(pname);

    buf = name.data();

    /* truncate propnames with a ':' in them at the ':' */
    if ((n = index(buf, PROP_DELIMITER)))
        *n = '\0';

    /* truncate propnames with a '\n' in them at the '\n' */
    if ((n = index(buf, '\n')))
        *n = '\0';

    if (!*buf)
        return;

    /* Every directory level costs a level of recursion wherever props
     * are walked (dump, load, copy, free). "@set me=a/a/a/.../x:1" with
     * a thousand levels made the database dump overflow its stack, so
     * the forked dump child died and the game silently stopped saving.
     * Refuse paths deeper than MAX_PROPDIR_DEPTH. */
    {
        int depth = 1;

        for (n = buf; *n; n++)
            if (*n == PROPDIR_DELIMITER && n[1] && n[1] != PROPDIR_DELIMITER)
                depth++;
        if (depth > MAX_PROPDIR_DEPTH)
            return;
    }

    if ((!(FLAGS(object) & LISTENER)) &&
        (string_prefix(buf, "_listen") ||
         string_prefix(buf, "~listen") ||
         string_prefix(buf, "@listen") ||
         string_prefix(buf, "_olisten") ||
         string_prefix(buf, "~olisten") ||
         string_prefix(buf, "@olisten") ||
         string_prefix(buf, "_alisten") || string_prefix(buf, "~alisten") || string_prefix(buf, "@alisten") || string_prefix(buf, "_aolisten") || string_prefix(buf, "~aolisten")
         || string_prefix(buf, "@aolisten"))) {
        FLAGS(object) |= LISTENER;
    }

    if ((!(FLAG2(object) & F2COMMAND)) &&
        (string_prefix(buf, "_command") || string_prefix(buf, "~command") || string_prefix(buf, "@command") || string_prefix(buf, "_ocommand") || string_prefix(buf, "~ocommand")
         || string_prefix(buf, "@ocommand"))) {
        FLAG2(object) |= F2COMMAND;
    }

    p = propdir_new_elem(&(DBFETCH(object)->properties), buf);

    /* free up any old values */
    clear_propnode(p);

    SetPFlagsRaw(p, dat->flags);
    if (PropFlags(p) & PROP_ISUNLOADED) {
        SetPDataUnion(p, dat->data);
        return;
    }

    switch (PropType(p)) {
        case PROP_STRTYP:
            if (!dat->data.str || !*dat->data.str) {
                SetPType(p, PROP_DIRTYP);
                SetPDataStr(p, NULL);
                if (!PropDir(p)) {
                    remove_property_nofetch(object, pname);
                }
            } else {
                SetPDataStr(p, alloc_string(dat->data.str));
            }
            break;
        case PROP_INTTYP:
            SetPDataVal(p, dat->data.val);
            if (!dat->data.val) {
                SetPType(p, PROP_DIRTYP);
                if (!PropDir(p))
                    remove_property_nofetch(object, pname);
            }
            break;
        case PROP_FLTTYP:
            SetPDataFVal(p, dat->data.fval);
            if (dat->data.fval == 0.0) {
                SetPType(p, PROP_DIRTYP);
                if (!PropDir(p))
                    remove_property_nofetch(object, pname);
            }
            break;
        case PROP_REFTYP:
            SetPDataRef(p, dat->data.ref);
            if (dat->data.ref == NOTHING) {
                SetPType(p, PROP_DIRTYP);
                SetPDataRef(p, 0);
                if (!PropDir(p))
                    remove_property_nofetch(object, pname);
            }
            break;
        case PROP_LOKTYP:
            SetPDataLok(p, dat->data.lok);
            break;
        case PROP_DIRTYP:
            SetPDataVal(p, 0);
            if (!PropDir(p))
                remove_property_nofetch(object, pname);
            break;
    }
}


void
set_property(dbref object, const char *pname, PData * dat)
{
    set_property_nofetch(object, pname, dat, 0);
    DBDIRTY(object);
}

/* adds a new property to an object */
void
add_prop_nofetch(dbref player, const char *pname, const char *type, int value)
{
    PData pdat;

    if (type && *type) {
        pdat.flags = PROP_STRTYP;
        pdat.data.str = (char *) type;
    } else if (value) {
        pdat.flags = PROP_INTTYP;
        pdat.data.val = value;
    } else {
        pdat.flags = PROP_DIRTYP;
        pdat.data.str = NULL;
    }
    set_property_nofetch(player, pname, &pdat, 0);
}

/* adds a new property to an object */
void
add_property(dbref player, const char *type, const char *pclass, int value)
{
    add_prop_nofetch(player, type, pclass, value);
    DBDIRTY(player);
}

void
remove_proplist_item(dbref player, PropPtr p, int allp)
{
    const char *ptr;

    /* if( tp_db_readonly ) return; *//* Why did we remove this? */

    if (!p)
        return;
    ptr = PropName(p);
    if (!allp) {
        if (Prop_SeeOnly(ptr))
            return;
        if (Prop_Hidden(ptr))
            return;

        if (ptr[0] == '_' && ptr[1] == '\0')
            return;
        if (PropFlags(p) & PROP_SYSPERMS)
            return;
    }
    /* notify(player, ptr); *//* Why did we put this here? */
    remove_property(player, ptr);
}


/* removes property list --- if it's not there then ignore */
void
remove_property_list(dbref player, int all)
{
    PropPtr l;
    PropPtr p;
    PropPtr n;

    /* if( tp_db_readonly ) return; *//* Why did we remove this? */

    if ((l = DBFETCH(player)->properties)) {
        p = first_node(l);
        while (p) {
            n = next_node(l, PropName(p));
            remove_proplist_item(player, p, all);
            l = DBFETCH(player)->properties;
            p = n;
        }
    }

    DBDIRTY(player);
}



/* removes property --- if it's not there then ignore */
void
remove_property_nofetch(dbref player, const char *type)
{
    PropPtr l;
    PropNameCopy name(type);
    char *w = name.data();

    /* if( tp_db_readonly ) return; *//* Why did we remove this? */


    l = DBFETCH(player)->properties;
    l = propdir_delete_elem(l, w);
    DBFETCH(player)->properties = l;
    if ((FLAGS(player) & LISTENER) && !(get_property(player, "_listen") ||
                                        get_property(player, "_olisten") ||
                                        get_property(player, "~listen") ||
                                        get_property(player, "~olisten") ||
                                        get_property(player, "@olisten") ||
                                        get_property(player, "@listen") ||
                                        get_property(player, "_alisten") ||
                                        get_property(player, "_aolisten") ||
                                        get_property(player, "~alisten") ||
                                        get_property(player, "~aolisten") || get_property(player, "@aolisten") || get_property(player, "@alisten")
        )) {
        FLAGS(player) &= ~LISTENER;
    }
    if ((FLAG2(player) & F2COMMAND) && !(get_property(player, "_command") ||
                                         get_property(player, "_ocommand") ||
                                         get_property(player, "~command") ||
                                         get_property(player, "~ocommand") || get_property(player, "@ocommand") || get_property(player, "@command")
        )) {
        FLAG2(player) &= ~F2COMMAND;
    }
    DBDIRTY(player);
}


void
remove_property(dbref player, const char *type)
{
    /* if( tp_db_readonly ) return; *//* Why did we remove this? */
    remove_property_nofetch(player, type);
}


PropPtr
get_property(dbref player, const char *type)
{
    PropPtr p;
    PropNameCopy name(type);

    p = propdir_get_elem(DBFETCH(player)->properties, name.data());
    return (p);
}


/* checks if object has property, returning 1 if it or any of it's contents has
   the property stated                                                      */
int
has_property(int descr, dbref player, dbref what, const char *type, const char *pclass, int value)
{
    dbref things;

    if (has_property_strict(descr, player, what, type, pclass, value))
        return 1;
    for (things = DBFETCH(what)->contents; things != NOTHING; things = DBFETCH(things)->next) {
        if (has_property(descr, player, things, type, pclass, value))
            return 1;
    }
    if (tp_lock_envcheck) {
        things = getparent(what);
        while (things != NOTHING) {
            if (has_property_strict(descr, player, things, type, pclass, value))
                return 1;
            things = getparent(things);
        }
    }
    return 0;
}


/* checks if object has property, returns 1 if it has the property */
int
has_property_strict(int descr, dbref player, dbref what, const char *type, const char *pclass, int value)
{
    PropPtr p;
    const char *str;
    char *ptr;
    char buf[BUFFER_LEN];

    p = get_property(what, type);

    if (p) {
        if (PropType(p) == PROP_STRTYP) {
            str = DoNull(PropDataUNCStr(p));
            ptr = do_parse_mesg(descr, player, what, str, "(Lock)", buf, (MPI_ISPRIVATE | MPI_ISLOCK));
            return (equalstr((char *) pclass, ptr));
        } else if (PropType(p) == PROP_INTTYP) {
            return (value == PropDataVal(p));
        } else {
            return 0;
        }
    }
    return 0;
}

/* return class (string value) of property */
const char *
get_property_class(dbref player, const char *type)
{
    PropPtr p;

    p = get_property(player, type);
    if (p) {
        if (PropType(p) != PROP_STRTYP)
            return (char *) NULL;

        return (PropDataUNCStr(p));
    } else {
        return (char *) NULL;
    }
}

/* return value of property */
MUFINT
get_property_value(dbref player, const char *type)
{
    PropPtr p;

    p = get_property(player, type);

    if (p) {
        if (PropType(p) != PROP_INTTYP)
            return 0;
        return (PropDataVal(p));
    } else {
        return 0;
    }
}

/* return float value of a property */
double
get_property_fvalue(dbref player, const char *pname)
{
    PropPtr p;

    p = get_property(player, pname);
    if (p) {
        if (PropType(p) != PROP_FLTTYP)
            return 0.0;
        return (PropDataFVal(p));
    } else {
        return 0.0;
    }
}

/* return boolexp lock of property */
dbref
get_property_dbref(dbref player, const char *pclass)
{
    PropPtr p;

    p = get_property(player, pclass);
    if (!p)
        return NOTHING;
    if (PropType(p) != PROP_REFTYP)
        return NOTHING;
    return PropDataRef(p);
}


/* return boolexp lock of property */
struct boolexp *
get_property_lock(dbref player, const char *pclass)
{
    PropPtr p;

    p = get_property(player, pclass);
    if (!p)
        return TRUE_BOOLEXP;
    if (PropType(p) != PROP_LOKTYP)
        return TRUE_BOOLEXP;
    return PropDataLok(p);
}


/* return flags of property */
int
get_property_flags(dbref player, const char *type)
{
    PropPtr p;

    p = get_property(player, type);

    if (p) {
        return (PropFlags(p));
    } else {
        return 0;
    }
}


/* return type of property */
int
get_property_type(dbref player, const char *type)
{
    PropPtr p;

    p = get_property(player, type);

    if (p) {
        return (PropType(p));
    } else {
        return 0;
    }
}

PropPtr
copy_prop(dbref old)
{
    PropPtr p, n = NULL;

    p = DBFETCH(old)->properties;
    copy_proplist(old, &n, p);
    return (n);
}

/* return old gender values for pronoun substitution code */
int
genderof(int descr, dbref player)
{
    const char *sexstr = NULL;

    sexstr = get_property_class(player, tp_sex_prop);
    while (sexstr && isspace(*sexstr))
        sexstr++;

    if (!sexstr || !*sexstr)
        return GENDER_UNASSIGNED;
    if (string_compare(sexstr, "male") == 0)
        return GENDER_MALE;
    if (string_compare(sexstr, "female") == 0)
        return GENDER_FEMALE;
    if (string_compare(sexstr, "neuter") == 0)
        return GENDER_NEUTER;
    return GENDER_UNASSIGNED;
}

/* return a pointer to the first property in a propdir and duplicates the
   property name into 'name'.  returns 0 if the property list is empty
   or does not exist. */
PropPtr
first_prop_nofetch(dbref player, const char *dir, PropPtr *list, char *name)
{
    PropPtr p;

    if (dir) {
        while (*dir && *dir == PROPDIR_DELIMITER) {
            dir++;
        }
    }
    if (!dir || !*dir) {
        *list = DBFETCH(player)->properties;
        p = first_node(*list);
        if (p) {
            strcpy(name, PropName(p));
        } else {
            *name = '\0';
        }
        return (p);
    }

    PropNameCopy buf(dir);

    *list = p = propdir_get_elem(DBFETCH(player)->properties, buf.data());
    if (!p) {
        *name = '\0';
        return NULL;
    }
    *list = PropDir(p);
    p = first_node(*list);
    if (p) {
        strcpy(name, PropName(p));
    } else {
        *name = '\0';
    }

    return (p);
}


/* first_prop() returns a pointer to the first property.
 * player    dbref of object that the properties are on.
 * dir       pointer to string name of the propdir
 * list      pointer to a proplist pointer.  Returns the root node.
 * name      printer to a string.  Returns the name of the first node.
 */

PropPtr
first_prop(dbref player, const char *dir, PropPtr *list, char *name)
{
    return (first_prop_nofetch(player, dir, list, name));
}



/* next_prop() returns a pointer to the next property node.
 * list    Pointer to the root node of the list.
 * prop    Pointer to the previous prop.
 * name    Pointer to a string.  Returns the name of the next property.
 */

PropPtr
next_prop(PropPtr list, PropPtr prop, char *name)
{
    PropPtr p = prop;

    if (!p || !(p = next_node(list, PropName(p))))
        return ((PropPtr) 0);

    strcpy(name, PropName(p));
    return (p);
}



/* next_prop_name() returns a ptr to the string name of the next property.
 * player   object the properties are on.
 * outbuf   pointer to buffer to return the next prop's name in.
 * name     pointer to the name of the previous property.
 *
 * Returns null if propdir doesn't exist, or if no more properties in list.
 * Call with name set to "" to get the first property of the root propdir.
 */

bool
next_prop_name(dbref player, std::string &out, const char *name)
{
    /* Built in a local string and moved into out at the end, so a
     * caller may pass out.c_str() as name. */
    std::string res;
    PropNameCopy buf(name);
    PropPtr p, l;

    if (!*name || name[strlen(name) - 1] == PROPDIR_DELIMITER) {
        l = DBFETCH(player)->properties;
        p = propdir_first_elem(l, buf.data());
        if (!p)
            return false;
        res = std::string(name) + PropName(p);
    } else {
/*        if (!(get_property(player,name))) {
	   *outbuf = '\0';
	   return NULL;
	}
*/
        const char *slash;

        l = DBFETCH(player)->properties;
        p = propdir_next_elem(l, buf.data());
        if (!p)
            return false;
        /* swap the last path component for the next prop's name (a
         * name with no '/' gives "/" + propname, as rindex did) */
        slash = strrchr(name, PROPDIR_DELIMITER);
        res.assign(name, slash ? slash - name : 0);
        res += PROPDIR_DELIMITER;
        res += PropName(p);
    }
    out = std::move(res);
    return true;
}

char *
next_prop_name(dbref player, char *outbuf, const char *name, size_t outlen)
{
    /* name is the caller's path as typed, and propdir lookups ignore
     * repeated '/', so a 60KB "d////..." still finds dir d; joined with
     * a long prop name it ran past outbuf ({listprops} smashed a 64KB
     * stack buffer this way). The name is built as a std::string and
     * copied out only when it fits; when it does not, the listing ends
     * as if there were no more properties. Building it apart from
     * outbuf also lets callers pass the same buffer as name. */
    std::string s;

    if (!next_prop_name(player, s, name) || s.size() >= outlen) {
        *outbuf = '\0';
        return NULL;
    }
    memcpy(outbuf, s.c_str(), s.size() + 1);
    return outbuf;
}


int
size_properties(dbref player, int load)
{
    return size_proplist(DBFETCH(player)->properties);
}


/* return true if a property contains a propdir */
int
is_propdir_nofetch(dbref player, const char *type)
{
    PropPtr p;
    PropNameCopy w(type);

    p = propdir_get_elem(DBFETCH(player)->properties, w.data());
    if (!p)
        return 0;
    return (PropDir(p) != (PropPtr) NULL);
}


int
is_propdir(dbref player, const char *type)
{
    return (is_propdir_nofetch(player, type));
}


PropPtr
regenvprop(dbref *where, const char *propname, int typ)
{
    PropPtr temp;

    temp = get_property(0, propname);

    if (temp && (!typ || PropType(temp) == typ))
        return temp;

    while (*where != NOTHING && *where != 0) {
        temp = get_property(*where, propname);

        if (temp && (!typ || PropType(temp) == typ))
            return temp;
        *where = getparent(*where);
    }
    return NULL;
}


PropPtr
envprop(dbref *where, const char *propname, int typ)
{
    PropPtr temp;

    while (*where != NOTHING) {
        temp = get_property(*where, propname);

        if (temp && (!typ || PropType(temp) == typ))
            return temp;
        *where = getparent(*where);
    }
    return NULL;
}


PropPtr
envprop_cmds(dbref *where, const char *propname, int typ)
{
    PropPtr temp;

    while (*where != NOTHING) {
        if (typ ? 1 : ((FLAG2(*where) & F2COMMAND) && !(FLAG2(*where) & F2NO_COMMAND)
                       && ((FLAGS(OWNER(*where)) & BUILDER)
                           || (MLevel(OWNER(*where)) >= LMAGE)))) {
            temp = get_property(*where, propname);

            if (temp)
                return temp;
        }
        *where = getparent(*where);
    }
    return NULL;
}


const char *
envpropstr(dbref *where, const char *propname)
{
    PropPtr temp;

    temp = envprop(where, propname, PROP_STRTYP);
    if (!temp)
        return NULL;
    if (PropType(temp) == PROP_STRTYP)
        return (PropDataUNCStr(temp));
    return NULL;
}


#ifndef SANITY
std::string
displayprop(dbref player, dbref obj, const char *name)
{
    char ubuf[BUFFER_LEN];
    char num[32];
    std::string pname;
    PropPtr p = get_property(obj, name);

    if (!p)
        return std::string(SYSGLOOM) + name + ": No such property.";

    pname = tct((std::string(name) + (PropDir(p) ? std::string(1, PROPDIR_DELIMITER) : std::string())).c_str());
    switch (PropType(p)) {
        case PROP_STRTYP:
            /* PropDataUNCStr may hand back a static buffer: keep it the
             * only such call in the expression */
            return SYSAQUA "str " SYSGREEN + pname + SYSRED ":" SYSCYAN + tct(PropDataUNCStr(p));
        case PROP_REFTYP:
            return SYSBROWN "ref " SYSGREEN + pname + SYSRED ":" + ansi_unparse_object(player, PropDataRef(p));
        case PROP_INTTYP:
            return SYSFOREST "int " SYSGREEN + pname + SYSRED ":" SYSYELLOW + std::to_string((long long) PropDataVal(p));
        case PROP_FLTTYP:
            snprintf(num, sizeof(num), "%.15g", PropDataFVal(p));
            return SYSNAVY "flt " SYSGREEN + pname + SYSRED ":" SYSBROWN + num;
        case PROP_LOKTYP:
            if (PropFlags(p) & PROP_ISUNLOADED)
                return SYSCRIMSON "lok " SYSGREEN + pname + SYSRED ":" SYSPURPLE "*UNLOCKED*";
            return SYSCRIMSON "lok " SYSGREEN + pname + SYSRED ":" SYSPURPLE + tct(unparse_boolexp(ubuf, player, PropDataLok(p), 1));
        case PROP_DIRTYP:
            return SYSWHITE "dir " SYSGREEN + pname + SYSRED ":";
    }
    return std::string();
}
#endif

int
db_get_single_prop(FILE * f, dbref obj, int pos)
{
    char getprop_buf[BUFFER_LEN * 3];
    char *name, *flags, *value, *p;
    int tpos = 0;
    bool do_diskbase_propvals;
    PData pdat;

#ifdef DISKBASE
    do_diskbase_propvals = tp_diskbase_propvals;
#else
    do_diskbase_propvals = 0;
#endif

    if (pos) {
        fseek(f, pos, 0);
    } else if (do_diskbase_propvals) {
        tpos = ftell(f);
    }
    name = fgets(getprop_buf, sizeof(getprop_buf), f);
    if (!name) {
        fprintf(stderr, "PANIC: Error reading property in from db file.\n");
        abort();
    }
    if (*name == '*') {
        if (!strcmp(name, "*End*\n")) {
            return 0;
        }
    }

    flags = index(name, PROP_DELIMITER);
    if (!flags) {               /* this usually means the db file has new lines in the
                                 * middle of properties. Something like this can be
                                 * salvaged by editing the props in question.
                                 */
        fprintf(stderr, "PANIC: Unable to find prop flags while loading props.\n");
        abort();
    }
    *flags++ = '\0';

    value = index(flags, PROP_DELIMITER);
    if (!value) {
        fprintf(stderr, "PANIC: Unable to find prop value while loading props.\n");
        abort();
    }
    *value++ = '\0';

    p = index(value, '\n');
    if (p)
        *p = '\0';

    if (!number(flags)) {
        fprintf(stderr, "PANIC: Prop flag was not a number. DB error.\n");
        abort();
    }

    pdat.flags = atoi(flags);

    switch (pdat.flags & PROP_TYPMASK) {
        case PROP_STRTYP:
            if (!do_diskbase_propvals || pos) {
                pdat.flags &= ~PROP_ISUNLOADED;
#if defined(COMPRESS) && defined(ARCHAIC_DATABASES)
                if (!(pdat.flags & PROP_COMPRESSED))
                    value = (char *) old_uncompress(value);
#endif
                pdat.data.str = value;
            } else {
                pdat.flags |= PROP_ISUNLOADED;
                pdat.data.pos = tpos;
            }
            break;
        case PROP_LOKTYP:
            if (!do_diskbase_propvals || pos) {
                pdat.flags &= ~PROP_ISUNLOADED;
                pdat.data.lok = parse_boolexp(-1, (dbref) 1, value, 32767);
            } else {
                pdat.flags |= PROP_ISUNLOADED;
                pdat.data.pos = tpos;
            }
            break;
        case PROP_INTTYP:
            if (!number(value)) {
                fprintf(stderr, "PANIC: INT prop had non-int value in db.\n");
                abort();
            }
            pdat.data.val = (MUFINT) strtoll(value, NULL, 10);
            break;
        case PROP_FLTTYP:
            if (!number(value) && !ifloat(value)) {
                char *tpnt = value;
                int dtemp = 0;

                if ((*tpnt == '+') || (*tpnt == '-')) {
                    if (*tpnt == '+') {
                        dtemp = 0;
                    } else {
                        dtemp = 1;
                    }
                    tpnt++;
                }
                tpnt[0] = toupper(tpnt[0]);
                tpnt[1] = toupper(tpnt[1]);
                tpnt[2] = toupper(tpnt[2]);
                if (!strncmp(tpnt, "INF", 3)) {
                    if (!dtemp)
                        pdat.data.fval = INF;
                    else
                        pdat.data.fval = NINF;
                } else {
                    if (!strncmp(tpnt, "NAN", 3)) {
                        pdat.data.fval = NAN;
                    } else {
                        fprintf(stderr, "PANIC:Float prop contained invalid value.\n");
                        abort();
                    }
                }
            } else {
                sscanf(value, "%lg", (double *) &pdat.data.fval);
            }
            break;
        case PROP_REFTYP:
            if (!number(value)) {
                fprintf(stderr, "PANIC:Ref prop contained non-numeric value.\n");
                abort();
            }
            pdat.data.ref = atoi(value);
            break;
        case PROP_DIRTYP:
            break;
    }
    set_property_nofetch(obj, name, &pdat, 1);

    return 1;
}


void
db_getprops(FILE * f, dbref obj)
{
    while (db_get_single_prop(f, obj, 0L)) ;
}


void
db_putprop(FILE * f, const char *dir, PropPtr p)
{
    /* A prop path and a string value can each be nearly BUFFER_LEN, and
     * every newline in the value is written as two bytes, so the line
     * could outgrow the old 2*BUFFER_LEN stack buffer. */
    std::string out;
    char fbuf[BUFFER_LEN];
    char num[24];               /* fits a 64-bit int and sign */
    const char *ptr2;
    char ubuf[BUFFER_LEN];


    if (PropType(p) == PROP_DIRTYP)
        return;

    out += dir + 1;
    out += PropName(p);
    out += (char) PROP_DELIMITER;
    out += intostr(num, PropFlagsRaw(p) & ~(PROP_TOUCHED | PROP_ISUNLOADED | PROP_NOASCIICHK));
    out += (char) PROP_DELIMITER;

    ptr2 = "";
    switch (PropType(p)) {
        case PROP_INTTYP:
            if (!PropDataVal(p))
                return;
            ptr2 = intostr(num, PropDataVal(p));
            break;
        case PROP_FLTTYP:
            if (!PropDataFVal(p))
                return;
            ptr2 = fltostr(fbuf, PropDataFVal(p));
            break;
        case PROP_REFTYP:
            if (PropDataRef(p) == NOTHING)
                return;
            ptr2 = intostr(num, (int) PropDataRef(p));
            break;
        case PROP_STRTYP:
            if (!*PropDataStr(p))
                return;
            //if (db_decompression_flag) {
            ptr2 = PropDataUNCStr(p);
            //} else {
            //    ptr2 = PropDataStr(p);
            //}
            break;
        case PROP_LOKTYP:
            if (PropFlags(p) & PROP_ISUNLOADED)
                return;
            if (PropDataLok(p) == TRUE_BOOLEXP)
                return;
            ptr2 = unparse_boolexp(ubuf, (dbref) 1, PropDataLok(p), 0);
            break;
    }
    for (; *ptr2; ptr2++) {
        if (*ptr2 != '\n') {
            out += *ptr2;
        } else {
            out += '\\';
            out += 'n';
        }
    }
    out += '\n';
    if (fputs(out.c_str(), f) == EOF) {
        fprintf(stderr, "PANIC: Unable to write to db to write prop.\n");
        abort();
    }
}


void
db_dump_props_rec(struct object *o, FILE * f, const char *dir, PropPtr p)
{
    if (!p)
        return;

    db_dump_props_rec(o, f, dir, AVL_LF(p));

    db_putprop(f, dir, p);

    if (PropDir(p)) {
        /* on the heap: a 64KB stack buffer per directory level let a
         * deep prop path overflow the dump's stack (and sprintf could
         * run past it with a long path) */
        std::string sub = std::string(dir) + PropName(p) + (char) PROPDIR_DELIMITER;

        db_dump_props_rec(o, f, sub.c_str(), PropDir(p));
    }
    db_dump_props_rec(o, f, dir, AVL_RT(p));
}


void
db_dump_props(FILE * f, struct object *o)
{
    db_dump_props_rec(o, f, "/", o->properties);
}


void
untouchprop_rec(PropPtr p)
{
    if (!p)
        return;
    SetPFlags(p, (PropFlags(p) & ~PROP_TOUCHED));
    untouchprop_rec(AVL_LF(p));
    untouchprop_rec(AVL_RT(p));
    untouchprop_rec(PropDir(p));
}

static dbref untouch_lastdone = 0;
void
untouchprops_incremental(int limit)
{
    PropPtr p;

    while (untouch_lastdone < db_top) {
        /* clear the touch flags */
        p = DBFETCH(untouch_lastdone)->properties;
        if (p) {
            if (!limit--)
                return;
            untouchprop_rec(p);
        }
        untouch_lastdone++;
    }
    untouch_lastdone = 0;
}


int
Prop_SysPerms(dbref player, const char *type)
{
    if (get_property_flags(player, type) & PROP_SYSPERMS)
        return 1;
    else
        return 0;
}

void
reflist_add(dbref obj, const char *propname, dbref toadd)
{
    PropPtr ptr;
    const char *temp;
    const char *list;
    int count = 0;
    int charcount = 0;
    char buf[BUFFER_LEN];
    char outbuf[BUFFER_LEN];

    ptr = get_property(obj, propname);
    if (ptr) {
        const char *pat = NULL;

        switch (PropType(ptr)) {
            case PROP_STRTYP:
                *outbuf = '\0';
                list = temp = PropDataUNCStr(ptr);
                sprintf(buf, "%d", toadd);
                while (*temp) {
                    if (*temp == '#') {
                        pat = buf;
                        count++;
                        charcount = temp - list;
                    } else if (pat) {
                        if (!*pat) {
                            if (!*temp || *temp == ' ') {
                                break;
                            }
                            pat = NULL;
                        } else if (*pat != *temp) {
                            pat = NULL;
                        } else {
                            pat++;
                        }
                    }
                    temp++;
                }
                if (pat && !*pat) {
                    if (charcount > 0) {
                        strncpy(outbuf, list, charcount - 1);
                        outbuf[charcount - 1] = '\0';
                    }
                    strcat(outbuf, temp);
                } else {
                    strcpy(outbuf, list);
                }
                sprintf(buf, " #%d", toadd);
                if (strlen(outbuf) + strlen(buf) < BUFFER_LEN) {
                    strcat(outbuf, buf);
                    for (temp = outbuf; isspace(*temp); temp++) ;
                    add_property(obj, propname, temp, 0);
                }
                break;
            case PROP_REFTYP:
                if (PropDataRef(ptr) != toadd) {
                    sprintf(outbuf, "#%d #%d", PropDataRef(ptr), toadd);
                    add_property(obj, propname, outbuf, 0);
                }
                break;
            default:
                sprintf(outbuf, "#%d", toadd);
                add_property(obj, propname, outbuf, 0);
                break;
        }
    } else {
        sprintf(outbuf, "#%d", toadd);
        add_property(obj, propname, outbuf, 0);
    }
}


void
reflist_del(dbref obj, const char *propname, dbref todel)
{
    PropPtr ptr;
    const char *temp;
    const char *list;
    int count = 0;
    int charcount = 0;
    char buf[BUFFER_LEN];
    char outbuf[BUFFER_LEN];

    ptr = get_property(obj, propname);
    if (ptr) {
        const char *pat = NULL;

        switch (PropType(ptr)) {
            case PROP_STRTYP:
                *outbuf = '\0';
                list = temp = PropDataUNCStr(ptr);
                sprintf(buf, "%d", todel);
                while (*temp) {
                    if (*temp == '#') {
                        pat = buf;
                        count++;
                        charcount = temp - list;
                    } else if (pat) {
                        if (!*pat) {
                            if (!*temp || *temp == ' ') {
                                break;
                            }
                            pat = NULL;
                        } else if (*pat != *temp) {
                            pat = NULL;
                        } else {
                            pat++;
                        }
                    }
                    temp++;
                }
                if (pat && !*pat) {
                    if (charcount > 0) {
                        strncpy(outbuf, list, charcount - 1);
                        outbuf[charcount - 1] = '\0';
                    }
                    strcat(outbuf, temp);
                    for (temp = outbuf; isspace(*temp); temp++) ;
                    add_property(obj, propname, temp, 0);
                }
                break;
            case PROP_REFTYP:
                if (PropDataRef(ptr) == todel) {
                    add_property(obj, propname, "", 0);
                }
                break;
            default:
                break;
        }
    }
}


int
reflist_find(dbref obj, const char *propname, dbref tofind)
{
    PropPtr ptr;
    const char *temp;
    int pos = 0;
    int count = 0;
    char buf[BUFFER_LEN];

    ptr = get_property(obj, propname);
    if (ptr) {
        const char *pat = NULL;

        switch (PropType(ptr)) {
            case PROP_STRTYP:
                temp = PropDataUNCStr(ptr);
                sprintf(buf, "%d", tofind);
                while (*temp) {
                    if (*temp == '#') {
                        pat = buf;
                        count++;
                    } else if (pat) {
                        if (!*pat) {
                            if (!*temp || *temp == ' ') {
                                break;
                            }
                            pat = NULL;
                        } else if (*pat != *temp) {
                            pat = NULL;
                        } else {
                            pat++;
                        }
                    }
                    temp++;
                }
                if (pat && !*pat) {
                    pos = count;
                }
                break;
            case PROP_REFTYP:
                if (PropDataRef(ptr) == tofind)
                    pos = 1;
                break;
            default:
                break;
        }
    }
    return pos;
}
