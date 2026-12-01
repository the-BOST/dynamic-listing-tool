/*
 * dynamic-listing-tool : liste dynamique des tools (TUI rouge + recherche texte / #hashtag)
 *
 *   tool              -> ouvre la liste, tout se gere dedans :
 *                        recherche, ajout (^A), modification (^E),
 *                        suppression (^D), hashtags (^T), aide (F1)
 *   tool <mots>       -> idem avec la recherche pre-remplie
 *
 * Le tool choisi est lance directement (sa commande, ou son nom a defaut).
 * Compilation : make   (gcc + ncursesw, binaire statique)
 */
#define _XOPEN_SOURCE 700
#define _XOPEN_SOURCE_EXTENDED 1
#define _GNU_SOURCE
#include <ncurses.h>
#include <limits.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <wchar.h>
#include <wctype.h>

/* rouge vif : couleur 196 = #ff0000 */
#define RED   "\033[0;1;38;5;196m"
#define DRED  "\033[0;38;5;196m"
#define RESET "\033[0m"
#define SEP   L"=========================================================="
#define MAXW  32
#define WLEN  128
#define FLEN  512

typedef struct {
    wchar_t *name, *desc, *run;
    wchar_t **tags;
    int ntags;
} Tool;

typedef struct { wchar_t *tag; int n; } TagCount;

static Tool *tools;
static int ntools, captools;
static TagCount *tagc;
static int ntagc;

static wchar_t **art;
static int nart;

static char exe_dir[PATH_MAX], db_path[PATH_MAX], art_path[PATH_MAX];

/* art par defaut (copie de art.txt), utilise si art.txt est absent */
static const wchar_t *DEFAULT_ART[] = {
    L"                      :::!~!!!!!:.",
    L"                  .xUHWH!! !!\?M88WHX:.",
    L"                .X*#M@$!!  !X!M$$$$$$WWx:.",
    L"               :!!!!!!\?H! :!$!$$$$$$$$$$8X:",
    L"              !!~  ~:~!! :~!$!#$$$$$$$$$$8X:",
    L"             :!~::!H!<   ~.U$X!\?R$$$$$$$$MM!",
    L"             ~!~!!!!~~ .:XW$$$U!!\?$$$$$$RMM!",
    L"               !:~~~ .:!M\"T#$$$$WX\?\?#MRRMMM!",
    L"               ~\?WuxiW*`   `\"#$$$$8!!!!\?\?!!!",
    L"             :X- M$$$$       `\"T#$T~!8$WUXU~",
    L"            :%`  ~#$$$m:        ~!~ \?$$$$$$",
    L"          :!`.-   ~T$$$$8xx.  .xWW- ~\"\"##*\"",
    L".....   -~~:<` !    ~\?T#$$@@W@*\?$$      /`",
    L"W$@@M!!! .!~~ !!     .:XUW$W!~ `\"~:    :",
    L"#\"~~`.:x%`!!  !H:   !WM$$$$Ti.: .!WUn+!`",
    L":::~:!!`:X~ .: \?H.!u \"$$$B$$$!W:U!T$$M~",
    L".~~   :X@!.-~   \?@WTWo(\"*$$$W$TH$! `",
    L"Wi.~!X$\?!-~    : \?$$$B$Wu(\"**$RM!",
    L"$R@i.~~ !     :   ~$$$$$B$$en:``",
    L"\?MXT@Wx.~    :     ~\"##*$$$$M~",
};
#define NDEFAULT ((int)(sizeof DEFAULT_ART / sizeof *DEFAULT_ART))

static const wchar_t *SMALL_ART[] = {
    L"  _____ ___   ___  _     ",
    L" |_   _/ _ \\ / _ \\| |    ",
    L"   | || | | | | | | |    ",
    L"   | || |_| | |_| | |___ ",
    L"   |_| \\___/ \\___/|_____|",
};
static const wchar_t *TINY_ART[] = { L"  ☠  T O O L  ☠" };
#define NSMALL ((int)(sizeof SMALL_ART / sizeof *SMALL_ART))

/* ------------------------------------------------------------ outils --- */

static void *xmalloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p) { perror("dynamic-listing-tool"); exit(1); }
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    p = realloc(p, n);
    if (!p) { perror("dynamic-listing-tool"); exit(1); }
    return p;
}

static wchar_t *wdup(const wchar_t *s)
{
    size_t n = wcslen(s);
    wchar_t *d = xmalloc((n + 1) * sizeof *d);
    wmemcpy(d, s, n + 1);
    return d;
}

static wchar_t *mb2w(const char *s)
{
    size_t n = mbstowcs(NULL, s, 0);
    wchar_t *d;
    if (n == (size_t)-1) {              /* pas de l'UTF-8 : on lit en latin1 */
        n = strlen(s);
        d = xmalloc((n + 1) * sizeof *d);
        for (size_t i = 0; i < n; i++) d[i] = (unsigned char)s[i];
        return d;
    }
    d = xmalloc((n + 1) * sizeof *d);
    mbstowcs(d, s, n + 1);
    return d;
}

static void wtrim(wchar_t *s)
{
    size_t n = wcslen(s), i = 0;
    while (n && iswspace(s[n - 1])) s[--n] = 0;
    while (s[i] && iswspace(s[i])) i++;
    if (i) wmemmove(s, s + i, n - i + 1);
}

/* minuscule + sans accent, 1 caractere -> 1 caractere (pour surligner) */
static wchar_t foldc(wchar_t c)
{
    static const wchar_t *from =
        L"àáâãäåçèéêëìíîïñòóôõöùúûüýÿ" L"ÀÁÂÃÄÅÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝ";
    static const wchar_t *to =
        L"aaaaaaceeeeiiiinooooouuuuyy" L"aaaaaaceeeeiiiinooooouuuuy";
    const wchar_t *p = c ? wcschr(from, c) : NULL;
    return p ? to[p - from] : (wchar_t)towlower(c);
}

static void fold(wchar_t *dst, const wchar_t *src, size_t cap)
{
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++) dst[i] = foldc(src[i]);
    dst[i] = 0;
}

static int cw(wchar_t c)
{
    int w = wcwidth(c);
    return w < 0 ? 1 : w;
}

static int wwidth(const wchar_t *s)
{
    int w = 0;
    while (*s) w += cw(*s++);
    return w;
}

static int valid_name(const wchar_t *s)
{
    if (!*s || *s == L'#' || *s == L'-') return 0;
    for (; *s; s++)
        if (!((*s >= L'a' && *s <= L'z') || (*s >= L'A' && *s <= L'Z') ||
              (*s >= L'0' && *s <= L'9') || wcschr(L"_.@+-:", *s)))
            return 0;
    return 1;
}

/* ------------------------------------------------------------ donnees --- */

static void init_paths(void)
{
    ssize_t n = readlink("/proc/self/exe", exe_dir, sizeof exe_dir - 1);
    char *slash;
    if (n > 0) {
        exe_dir[n] = 0;
        if ((slash = strrchr(exe_dir, '/'))) *slash = 0;
    } else {
        strcpy(exe_dir, ".");
    }
    const char *env = getenv("TOOL_DB");
    if (env && *env) snprintf(db_path, sizeof db_path, "%s", env);
    else snprintf(db_path, sizeof db_path, "%s/tools.db", exe_dir);
    const char *ea = getenv("TOOL_ART");
    if (ea && *ea) snprintf(art_path, sizeof art_path, "%s", ea);
    else snprintf(art_path, sizeof art_path, "%s/art.txt", exe_dir);
}

/* ajoute les tags de text (avec ou sans #) a ceux deja presents */
static void add_tags(Tool *t, const wchar_t *text)
{
    wchar_t *copy = wdup(text), *save = NULL, *tok;
    for (tok = wcstok(copy, L" \t,#", &save); tok; tok = wcstok(NULL, L" \t,#", &save)) {
        wchar_t f[WLEN];
        int ok = 1, dup = 0;
        fold(f, tok, WLEN);
        for (wchar_t *c = f; *c; c++)
            if (!((*c >= L'a' && *c <= L'z') || (*c >= L'0' && *c <= L'9') ||
                  *c == L'_' || *c == L'-'))
                ok = 0;
        for (int i = 0; i < t->ntags; i++)
            if (!wcscmp(t->tags[i], f)) dup = 1;
        if (!ok || dup || !*f) continue;
        t->tags = xrealloc(t->tags, (t->ntags + 1) * sizeof *t->tags);
        t->tags[t->ntags++] = wdup(f);
    }
    free(copy);
}

static void tags_str(const Tool *t, wchar_t *out, size_t cap)
{
    out[0] = 0;
    for (int i = 0; i < t->ntags; i++) {
        size_t n = wcslen(out);
        swprintf(out + n, cap - n, L"%s#%ls", i ? " " : "", t->tags[i]);
    }
}

static void free_tool(Tool *t)
{
    free(t->name); free(t->desc); free(t->run);
    for (int i = 0; i < t->ntags; i++) free(t->tags[i]);
    free(t->tags);
}

static void push_tool(Tool t)
{
    if (ntools == captools) {
        captools = captools ? captools * 2 : 32;
        tools = xrealloc(tools, captools * sizeof *tools);
    }
    tools[ntools++] = t;
}

static int find_tool(const wchar_t *name)
{
    for (int i = 0; i < ntools; i++)
        if (!wcscmp(tools[i].name, name)) return i;
    return -1;
}

static void remove_tool(int i)
{
    free_tool(&tools[i]);
    memmove(&tools[i], &tools[i + 1], (ntools - i - 1) * sizeof *tools);
    ntools--;
}

static int cmp_tag(const void *a, const void *b)
{
    const TagCount *x = a, *y = b;
    return x->n != y->n ? y->n - x->n : wcscmp(x->tag, y->tag);
}

static void count_tags(void)
{
    free(tagc);
    tagc = NULL;
    ntagc = 0;
    for (int i = 0; i < ntools; i++)
        for (int j = 0; j < tools[i].ntags; j++) {
            int k;
            for (k = 0; k < ntagc; k++)
                if (!wcscmp(tagc[k].tag, tools[i].tags[j])) break;
            if (k == ntagc) {
                tagc = xrealloc(tagc, (ntagc + 1) * sizeof *tagc);
                tagc[ntagc++] = (TagCount){ tools[i].tags[j], 0 };
            }
            tagc[k].n++;
        }
    qsort(tagc, ntagc, sizeof *tagc, cmp_tag);
}

/* format : nom | description | #tags | commande (le reste de la ligne) */
static void load_db(void)
{
    FILE *f = fopen(db_path, "r");
    char *line = NULL;
    size_t cap = 0;
    if (f) {
        while (getline(&line, &cap, f) != -1) {
            wchar_t *w = mb2w(line), *fl[4] = { w, L"", L"", L"" }, *p = w;
            int nf = 1;
            wtrim(w);
            if (!*w || *w == L'#') { free(w); continue; }
            while (nf < 4 && (p = wcschr(p, L'|'))) { *p++ = 0; fl[nf++] = p; }
            for (int i = 0; i < nf; i++) wtrim(fl[i]);
            if (*fl[0] && find_tool(fl[0]) < 0) {
                Tool t = { wdup(fl[0]), wdup(fl[1]), wdup(fl[3]), NULL, 0 };
                add_tags(&t, fl[2]);
                push_tool(t);
            }
            free(w);
        }
        free(line);
        fclose(f);
    }
    count_tags();
}

static int cmp_tool(const void *a, const void *b)
{
    return wcscasecmp(((const Tool *)a)->name, ((const Tool *)b)->name);
}

static void pad(FILE *f, const wchar_t *s, int w)
{
    fprintf(f, "%ls", s);
    for (int n = wwidth(s); n < w; n++) fputc(' ', f);
}

static int save_db(void)
{
    char tmp[PATH_MAX + 8];
    int wn = 0, wd = 0;
    wchar_t tg[FLEN];
    FILE *f;

    qsort(tools, ntools, sizeof *tools, cmp_tool);
    for (int i = 0; i < ntools; i++) {
        if (wwidth(tools[i].name) > wn) wn = wwidth(tools[i].name);
        if (wwidth(tools[i].desc) > wd) wd = wwidth(tools[i].desc);
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", db_path);
    if (!(f = fopen(tmp, "w"))) return -1;
    fprintf(f, "# dynamic-listing-tool : une commande par ligne\n"
               "#   nom | description | #tags | commande a executer (optionnel, cree l'alias)\n"
               "# les lignes qui commencent par # sont ignorees\n\n");
    for (int i = 0; i < ntools; i++) {
        tags_str(&tools[i], tg, FLEN);
        pad(f, tools[i].name, wn);
        fprintf(f, " | ");
        pad(f, tools[i].desc, wd);
        fprintf(f, " | %ls", tg);
        if (*tools[i].run) fprintf(f, " | %ls", tools[i].run);
        fputc('\n', f);
    }
    if (fclose(f) || rename(tmp, db_path)) return -1;
    count_tags();
    return 0;
}

static void load_art(void)
{
    FILE *f = fopen(art_path, "r");
    char *line = NULL;
    size_t cap = 0;
    if (f) {
        while (getline(&line, &cap, f) != -1) {
            wchar_t *w = mb2w(line);
            size_t n = wcslen(w);
            while (n && iswspace(w[n - 1])) w[--n] = 0;
            art = xrealloc(art, (nart + 1) * sizeof *art);
            art[nart++] = w;
        }
        free(line);
        fclose(f);
        while (nart && !*art[nart - 1]) free(art[--nart]);
    }
    if (!nart) {
        for (int i = 0; i < NDEFAULT; i++) {
            art = xrealloc(art, (nart + 1) * sizeof *art);
            art[nart++] = wdup(DEFAULT_ART[i]);
        }
    }
}

/* ---------------------------------------------------------- recherche --- */

static wchar_t qwords[MAXW][WLEN];   /* mots normaux (fold) */
static int nqwords;
static wchar_t qtags[MAXW][WLEN];    /* #tags (fold, avec le #) */
static int nqtags;

typedef struct { int score, idx; } Hit;

static int cmp_hit(const void *a, const void *b)
{
    const Hit *x = a, *y = b;
    if (x->score != y->score) return y->score - x->score;
    return wcscasecmp(tools[x->idx].name, tools[y->idx].name);
}

/* mots -> nom/description/tags ; #tag -> prefixe d'un hashtag ; ET logique */
static int search(const wchar_t *query, int *res)
{
    wchar_t copy[FLEN], *save = NULL, *tok;
    Hit *hits = xmalloc((ntools + 1) * sizeof *hits);
    int nh = 0;

    nqwords = nqtags = 0;
    fold(copy, query, FLEN);
    for (tok = wcstok(copy, L" ", &save); tok; tok = wcstok(NULL, L" ", &save)) {
        if (tok[0] == L'#') {
            if (tok[1] && nqtags < MAXW) wcsncpy(qtags[nqtags++], tok, WLEN - 1);
        } else if (nqwords < MAXW) {
            wcsncpy(qwords[nqwords++], tok, WLEN - 1);
        }
    }
    for (int i = 0; i < ntools; i++) {
        Tool *t = &tools[i];
        int ok = 1, score = 0;
        for (int q = 0; q < nqtags && ok; q++) {
            int found = 0;
            for (int j = 0; j < t->ntags && !found; j++)
                found = !wcsncmp(t->tags[j], qtags[q] + 1, wcslen(qtags[q] + 1));
            ok = found;
        }
        if (!ok) continue;

        size_t hl = wcslen(t->name) + wcslen(t->desc) + 8;
        for (int j = 0; j < t->ntags; j++) hl += wcslen(t->tags[j]) + 2;
        wchar_t *hay = xmalloc(hl * sizeof *hay), *raw = xmalloc(hl * sizeof *raw);
        wchar_t name[FLEN];
        swprintf(raw, hl, L"%ls %ls", t->name, t->desc);
        for (int j = 0; j < t->ntags; j++) {
            wcscat(raw, L" ");
            wcscat(raw, t->tags[j]);
        }
        fold(hay, raw, hl);
        fold(name, t->name, FLEN);
        for (int q = 0; q < nqwords && ok; q++) {
            ok = wcsstr(hay, qwords[q]) != NULL;
            if (!wcscmp(name, qwords[q])) score += 10;
            else if (!wcsncmp(name, qwords[q], wcslen(qwords[q]))) score += 3;
            else if (wcsstr(name, qwords[q])) score += 2;
        }
        free(hay);
        free(raw);
        if (ok) hits[nh++] = (Hit){ score, i };
    }
    qsort(hits, nh, sizeof *hits, cmp_hit);
    for (int i = 0; i < nh; i++) res[i] = hits[i].idx;
    free(hits);
    return nh;
}

/* marque les caracteres de text qui correspondent a un des mots */
static void mark(const wchar_t *text, char *m, wchar_t (*ws)[WLEN], int nw)
{
    size_t n = wcslen(text);
    wchar_t *low = xmalloc((n + 1) * sizeof *low);
    fold(low, text, n + 1);
    for (int k = 0; k < nw; k++) {
        const wchar_t *w = ws[k];
        size_t wl = wcslen(w);
        if (!wl) continue;
        for (wchar_t *p = wcsstr(low, w); p; p = wcsstr(p + wl, w))
            memset(m + (p - low), 1, wl);
    }
    free(low);
}

/* ---------------------------------------------------------------- GUI --- */

static attr_t C_TXT, C_HI, C_DARK;
static const wchar_t **cur_art;
static int ncur_art;

static void init_colors(void)
{
    short bg = -1;
    int many;
    start_color();
    if (use_default_colors() == ERR) bg = COLOR_BLACK;
    many = COLORS >= 256;
    /* couleur du theme : index 256-couleurs via TOOL_COLOR (defaut 196 = rouge vif) */
    int col = 196, col2 = 160;
    const char *ec = getenv("TOOL_COLOR");
    if (ec && *ec) { col = atoi(ec); col2 = col; }
    short fb = (col == 196) ? COLOR_RED : COLOR_BLUE;  /* repli en 8 couleurs */
    init_pair(1, many ? col : fb, bg);
    init_pair(2, many ? col2 : fb, bg);
    C_TXT = COLOR_PAIR(1) | (many ? 0 : A_BOLD);
    C_HI = COLOR_PAIR(1) | A_BOLD;
    C_DARK = COLOR_PAIR(2);
}

static void start_tui(void)
{
    set_escdelay(25);
    initscr();
    raw();
    noecho();
    nonl();
    keypad(stdscr, TRUE);
    init_colors();
    curs_set(1);
}

/* ecrit s (n caracteres, -1 = tout) en y,x ; renvoie la colonne suivante */
static int put(int y, int x, const wchar_t *s, int n, attr_t a)
{
    int H, W, lim, i = 0, cx = x;
    getmaxyx(stdscr, H, W);
    if (n < 0) n = wcslen(s);
    if (y < 0 || y >= H || x < 0 || x >= W) return W;
    lim = W - (y == H - 1 ? 1 : 0);
    while (i < n && s[i] && cx + cw(s[i]) <= lim) cx += cw(s[i++]);
    if (i) {
        attron(a);
        mvaddnwstr(y, x, s, i);
        attroff(a);
    }
    return i < n ? W : cx;
}

static int put_marked(int y, int x, const wchar_t *text, wchar_t (*ws)[WLEN], int nw,
                      wchar_t (*ws2)[WLEN], int nw2, attr_t a, attr_t ma)
{
    int n = wcslen(text), i = 0;
    char *m = xmalloc(n + 1);
    memset(m, 0, n + 1);
    mark(text, m, ws, nw);
    if (ws2) mark(text, m, ws2, nw2);
    while (i < n) {
        int j = i;
        while (j < n && m[j] == m[i]) j++;
        x = put(y, x, text + i, j - i, m[i] ? ma : a);
        i = j;
    }
    free(m);
    return x;
}

static void pick_art(int h, int need)
{
    if (h - nart >= need) { cur_art = (const wchar_t **)art; ncur_art = nart; }
    else if (h - NSMALL >= need) { cur_art = SMALL_ART; ncur_art = NSMALL; }
    else { cur_art = TINY_ART; ncur_art = 1; }
}

static int draw_header(int h)
{
    int y = 0;
    for (int i = 0; i < ncur_art && y < h; i++) put(y++, 0, cur_art[i], -1, C_HI);
    put(y++, 0, SEP, -1, C_DARK);
    return y;
}

/* ligne de statut (sinon separateur) + ligne des touches, en bas */
static void draw_footer(const wchar_t *status, const wchar_t *keys)
{
    int h = getmaxy(stdscr);
    if (status && *status) put(h - 2, 0, status, -1, C_HI);
    else put(h - 2, 0, SEP, -1, C_DARK);
    put(h - 1, 0, keys, -1, C_DARK);
}

typedef struct {
    wchar_t query[FLEN];
    wchar_t status[FLEN];                /* message en bas de l'ecran */
    wchar_t focus[FLEN];                 /* nom a selectionner au prochain dessin */
    wchar_t del[FLEN];                   /* commande en attente de confirmation */
    int sel, top, vis, confirm;
    int *res, nres;
    int item_y[256], item_i[256], nitems;
} UI;
/* dernier mot de la requete s'il commence par # (et qu'on est dessus) */
static const wchar_t *last_hashtag(const wchar_t *q)
{
    size_t n = wcslen(q);
    const wchar_t *sp;
    if (!n || q[n - 1] == L' ') return NULL;
    sp = wcsrchr(q, L' ');
    sp = sp ? sp + 1 : q;
    return *sp == L'#' ? sp : NULL;
}

/* Tab : complete le #tag en cours dans s (buffer de taille FLEN) */
static void complete_tag(wchar_t *s)
{
    const wchar_t *lt = last_hashtag(s);
    wchar_t pref[WLEN], common[WLEN] = L"";
    int nc = 0;
    if (!lt) return;
    fold(pref, lt + 1, WLEN);
    for (int i = 0; i < ntagc; i++) {
        if (wcsncmp(tagc[i].tag, pref, wcslen(pref))) continue;
        if (!nc++) {
            wcsncpy(common, tagc[i].tag, WLEN - 1);
        } else {
            size_t k = 0;
            while (common[k] && common[k] == tagc[i].tag[k]) k++;
            common[k] = 0;
        }
    }
    if (!nc) return;
    size_t at = lt - s + 1;
    swprintf(s + at, FLEN - at, nc == 1 ? L"%ls " : L"%ls", common);
}

/* complete le mot w (place pour cap caracteres) avec le plus long debut
   commun des noms de commandes qui commencent par lui ; 1 si w a change */
static int complete_name(wchar_t *w, size_t cap)
{
    size_t wl = wcslen(w), cl = 0;
    const wchar_t *first = NULL;
    for (int i = 0; i < ntools; i++) {
        const wchar_t *nm = tools[i].name;
        if (wcsncasecmp(nm, w, wl)) continue;
        if (!first) {
            first = nm;
            cl = wcslen(nm);
        } else {
            size_t k = 0;
            while (k < cl && towlower(first[k]) == towlower(nm[k])) k++;
            cl = k;
        }
    }
    if (!first || cl <= wl || cl >= cap) return 0;
    wmemcpy(w, first, cl);
    w[cl] = 0;
    return 1;
}

/* Tab dans la recherche : calcule dans out (cap) la requete completee.
   #tag -> complete le tag ; mot -> debut commun des noms qui commencent
   par ce mot, sinon le nom de la commande selectionnee. 1 si ca change */
static int complete_query(const UI *u, wchar_t *out, size_t cap)
{
    wchar_t *w, base[FLEN];
    if (cap > FLEN) cap = FLEN;
    wcsncpy(out, u->query, cap - 1);
    out[cap - 1] = 0;
    for (size_t n = wcslen(out); n && out[n - 1] == L' '; ) out[--n] = 0;
    wcscpy(base, out);
    if (last_hashtag(out)) complete_tag(out);
    else {
        w = wcsrchr(out, L' ');
        w = w ? w + 1 : out;
        if (!complete_name(w, cap - (w - out)) && u->nres)
            swprintf(w, cap - (w - out), L"%ls", tools[u->res[u->sel]].name);
    }
    return wcscmp(out, base) != 0;
}

/* position de u->focus dans les resultats, -1 si absent */
static int find_res(const UI *u)
{
    for (int i = 0; i < u->nres; i++)
        if (!wcscmp(tools[u->res[i]].name, u->focus)) return i;
    return -1;
}

static void draw_list(UI *u)
{
    int h, w, y, x, list_top, list_h;
    wchar_t buf[FLEN];
    getmaxyx(stdscr, h, w);
    erase();
    u->res = xrealloc(u->res, (ntools + 1) * sizeof *u->res);
    u->nres = search(u->query, u->res);
    if (*u->focus) {                    /* apres ajout / modif : on le montre */
        int f = find_res(u);
        if (f < 0 && *u->query) {
            u->query[0] = 0;
            u->nres = search(u->query, u->res);
            f = find_res(u);
        }
        if (f >= 0) u->sel = f;
        u->focus[0] = 0;
    }
    if (u->sel >= u->nres) u->sel = u->nres ? u->nres - 1 : 0;

    pick_art(h, 8);
    y = draw_header(h);
    x = put(y, 0, L"  > LISTE DES COMMANDES AJOUTÉES :", -1, C_HI);
    swprintf(buf, FLEN, L"[%d/%d]", u->nres, ntools);
    put(y++, x + 2, buf, -1, C_TXT);

    /* barre de recherche (+ ce que Tab va completer, en sombre) */
    x = put(y, 0, L"  [?] ", -1, C_HI);
    x = put(y, x, L"recherche > ", -1, C_TXT);
    int cy = y, cx;
    if (*u->query) {
        cx = put(y, x, u->query, -1, C_HI);
        size_t ql = wcslen(u->query);
        if (!last_hashtag(u->query) && complete_query(u, buf, FLEN)) {
            if (!wcsncasecmp(buf, u->query, ql)) put(y, cx, buf + ql, -1, C_DARK);
            else { x = put(y, cx, L"   Tab → ", -1, C_DARK); put(y, x, buf, -1, C_DARK); }
        }
    } else {
        cx = x;
        put(y, x, L"nom ou description ...  (Tab complète)", -1, C_DARK);
    }
    y++;
    put(y++, 0, SEP, -1, C_DARK);

    /* liste */
    list_top = y;
    list_h = h - list_top - 2;
    u->vis = list_h / 3 > 0 ? list_h / 3 : 1;
    if (u->vis > 256) u->vis = 256;
    if (u->sel < u->top) u->top = u->sel;
    else if (u->sel >= u->top + u->vis) u->top = u->sel - u->vis + 1;
    if (u->top > u->nres - u->vis) u->top = u->nres - u->vis;
    if (u->top < 0) u->top = 0;
    u->nitems = 0;

    if (!u->nres)
        put(y + 1, 2, ntools ? L"[x] aucune commande ne correspond.   ^A pour l'ajouter"
                             : L"[x] liste vide : ^A pour ajouter une commande", -1, C_TXT);
    for (int i = u->top; i < u->nres && i < u->top + u->vis; i++) {
        Tool *t = &tools[u->res[i]];
        int on = i == u->sel;
        attr_t na = on ? (C_HI | A_REVERSE) : C_HI;
        u->item_y[u->nitems] = y;
        u->item_i[u->nitems++] = i;
        x = put(y, 0, on ? L" ➤ " : L"   ", -1, C_HI);
        x = put(y, x, L"[$] ", -1, on ? C_HI : C_TXT);
        put_marked(y, x, t->name, qwords, nqwords, NULL, 0, na, na | A_UNDERLINE);
        x = put(y + 1, 0, L"      └── ", -1, C_TXT);
        put_marked(y + 1, x, t->desc, qwords, nqwords, NULL, 0,
                   on ? (C_TXT | A_BOLD) : C_TXT, C_HI | A_UNDERLINE);
        y += 3;
    }

    if (u->nres > u->vis) {
        int span = u->nres - u->vis;
        put(list_top + (u->top * (list_h - 1)) / span, w - 1, L"█", -1, C_DARK);
    }
    draw_footer(u->status, L" ⏎ choisir  ^A ajouter  ^E modifier  ^D supprimer"
                           L"  ^T #tags  F1 aide  Échap quitter");
    move(cy, cx < w ? cx : w - 1);
    refresh();
}

static void query_edit(wchar_t *q, wint_t k)
{
    size_t n = wcslen(q);
    if (k == 0x7f || k == 0x08) {
        if (n) q[n - 1] = 0;
    } else if (k == 0x17) {                         /* ^W : un mot */
        while (n && q[n - 1] == L' ') q[--n] = 0;
        while (n && q[n - 1] != L' ') q[--n] = 0;
    } else if (k == 0x15) {                         /* ^U : tout */
        q[0] = 0;
    } else if (iswprint(k) && n + 2 < FLEN) {
        q[n] = k;
        q[n + 1] = 0;
    }
}

/* ----------------------------------------- formulaire ajout / modif --- */

typedef struct { wchar_t buf[FLEN]; int cur; } Field;

#define NF 4                         /* nom, description, hashtags, commande */

static const wchar_t *LABELS[NF] = {
    L"  [$] nom de la commande",
    L"      └── description",
    L"      #   hashtags",
    L"      >_  commande à exécuter",
};
static const wchar_t *HINTS[NF] = {
    L"le nom tapé dans le shell (alias existant ou nouveau)   Tab complète un nom existant",
    L"ce que fait la commande",
    L"séparés par des espaces, ex : #osint #web   Tab complète un #tag existant",
    L"optionnel : crée l'alias  (vide si l'alias existe déjà dans ton .bashrc)",
};

static void field_set(Field *f, const wchar_t *s)
{
    wcsncpy(f->buf, s, FLEN - 1);
    f->buf[FLEN - 1] = 0;
    f->cur = wcslen(f->buf);
}

static void field_key(Field *f, wint_t k, int is_code)
{
    int n = wcslen(f->buf);
    if (is_code) {
        switch (k) {
        case KEY_LEFT:  if (f->cur > 0) f->cur--; break;
        case KEY_RIGHT: if (f->cur < n) f->cur++; break;
        case KEY_HOME:  f->cur = 0; break;
        case KEY_END:   f->cur = n; break;
        case KEY_BACKSPACE: field_key(f, 0x7f, 0); break;
        case KEY_DC:
            if (f->cur < n) wmemmove(f->buf + f->cur, f->buf + f->cur + 1, n - f->cur);
            break;
        }
        return;
    }
    if (k == 0x7f || k == 0x08) {
        if (f->cur > 0) {
            wmemmove(f->buf + f->cur - 1, f->buf + f->cur, n - f->cur + 1);
            f->cur--;
        }
    } else if (k == 0x01) {
        f->cur = 0;
    } else if (k == 0x05) {
        f->cur = n;
    } else if (k == 0x15) {
        f->buf[0] = 0;
        f->cur = 0;
    } else if (k == 0x17) {
        int s = f->cur;
        while (s > 0 && f->buf[s - 1] == L' ') s--;
        while (s > 0 && f->buf[s - 1] != L' ') s--;
        wmemmove(f->buf + s, f->buf + f->cur, n - f->cur + 1);
        f->cur = s;
    } else if (iswprint(k) && n + 2 < FLEN) {
        wmemmove(f->buf + f->cur + 1, f->buf + f->cur, n - f->cur + 1);
        f->buf[f->cur++] = k;
    }
}

static void fill_fields(Field *F, int i)
{
    wchar_t tg[FLEN];
    tags_str(&tools[i], tg, FLEN);
    field_set(&F[0], tools[i].name);
    field_set(&F[1], tools[i].desc);
    field_set(&F[2], tg);
    field_set(&F[3], tools[i].run);
}

static void draw_form(Field *F, int foc, const wchar_t *status, const wchar_t *orig)
{
    int h, w, y, lw = 0, vx, cy = 0, cx = 0;
    wchar_t buf[FLEN];
    getmaxyx(stdscr, h, w);
    erase();
    pick_art(h, 16);
    y = draw_header(h);
    if (*orig) {
        swprintf(buf, FLEN, L"  > MODIFIER : %ls", orig);
        put(y, 0, buf, -1, C_HI);
    } else {
        put(y, 0, L"  > AJOUTER UNE COMMANDE", -1, C_HI);
    }
    y += 2;
    for (int i = 0; i < NF; i++) if (wwidth(LABELS[i]) > lw) lw = wwidth(LABELS[i]);
    vx = lw + 3;
    for (int i = 0; i < NF; i++) {
        int on = i == foc, avail = w - vx - 1, off;
        put(y, 0, LABELS[i], -1, on ? C_HI : C_TXT);
        put(y, lw, on ? L" > " : L" : ", -1, on ? C_HI : C_DARK);
        off = F[i].cur > avail - 1 ? F[i].cur - avail + 1 : 0;
        if (off < 0) off = 0;
        if (*F[i].buf) put(y, vx, F[i].buf + off, -1, on ? (C_HI | A_UNDERLINE) : C_TXT);
        else if (!on) put(y, vx, L"...", -1, C_DARK);
        if (on) { cy = y; cx = vx; for (int k = off; k < F[i].cur; k++) cx += cw(F[i].buf[k]); }
        y += 2;
    }
    put(y, 4, HINTS[foc], -1, C_DARK);
    draw_footer(status, L" ↑↓ / ⏎ / Tab champ suivant   ^S ou ⏎ sur le dernier = enregistrer"
                        L"   Échap annuler");
    move(cy, cx < w ? cx : w - 1);
    refresh();
}

/* enregistre le formulaire (orig = nom avant modif, "" = ajout).
   0 ok, -1 nom refuse, 1 enregistre en memoire mais pas sur le disque */
static int apply_tool(const wchar_t *orig, Field *F, wchar_t *err)
{
    wchar_t name[FLEN], desc[FLEN], run[FLEN];
    int o = *orig ? find_tool(orig) : -1, i;
    wcscpy(name, F[0].buf); wtrim(name);
    wcscpy(desc, F[1].buf); wtrim(desc);
    wcscpy(run, F[3].buf);  wtrim(run);
    for (wchar_t *p = desc; *p; p++) if (*p == L'|') *p = L'/';
    if (!valid_name(name)) {
        wcscpy(err, *name ? L"  [x] nom invalide : pas d'espace ni de caractères spéciaux"
                          : L"  [x] le nom est obligatoire");
        return -1;
    }
    if ((i = find_tool(name)) >= 0 && i != o) {
        swprintf(err, FLEN, L"  [x] '%ls' existe déjà", name);
        return -1;
    }
    Tool t = { wdup(name), wdup(desc), wdup(run), NULL, 0 };
    add_tags(&t, F[2].buf);
    if (o >= 0) remove_tool(o);
    push_tool(t);
    if (save_db()) {
        swprintf(err, FLEN, L"  [x] impossible d'écrire %s", db_path);
        return 1;
    }
    return 0;
}

/* formulaire dans la TUI : idx >= 0 modifie tools[idx], sinon ajout (init =
   nom pre-rempli). 1 si enregistre (nom dans done, erreur eventuelle dans
   msg), 0 si annule */
static int run_form(int idx, const wchar_t *init, wchar_t *done, wchar_t *msg)
{
    Field F[NF] = { 0 };
    wchar_t orig[FLEN] = L"", status[FLEN] = L"";
    int foc = 0, r;
    wint_t k;

    if (idx >= 0) {
        wcsncpy(orig, tools[idx].name, FLEN - 1);
        fill_fields(F, idx);
        foc = 1;
    } else if (init) {
        field_set(&F[0], init);
        foc = *init ? 1 : 0;
    }
    for (;;) {
        draw_form(F, foc, status, orig);
        r = get_wch(&k);
        if (r == ERR || (r == KEY_CODE_YES && k == KEY_RESIZE)) continue;
        status[0] = 0;
        if (r == OK && (k == 27 || k == 3)) return 0;
        int next = 0, prev = 0, save = 0, last = foc == NF - 1;
        if ((r == OK && (k == L'\r' || k == L'\n')) || (r == KEY_CODE_YES && k == KEY_ENTER)) {
            if (last) save = 1; else next = 1;
        }
        else if (r == OK && k == 0x13) save = 1;                         /* ^S */
        else if (r == KEY_CODE_YES && k == KEY_DOWN) next = 1;
        else if (r == KEY_CODE_YES && (k == KEY_UP || k == KEY_BTAB)) prev = 1;
        else if (r == OK && k == L'\t') {
            /* nom : complete avec les noms existants ; hashtags : le #tag en cours */
            Field *f = &F[foc];
            wchar_t before[FLEN];
            wcscpy(before, f->buf);
            if (foc == 0) complete_name(f->buf, FLEN);
            else if (foc == 2 && f->cur == (int)wcslen(f->buf)) complete_tag(f->buf);
            if (wcscmp(before, f->buf)) f->cur = wcslen(f->buf);
            else next = 1;
        }
        else field_key(&F[foc], k, r == KEY_CODE_YES);

        /* nom existant tape en mode ajout : on passe en modification */
        if ((next || prev || save) && foc == 0 && !*orig) {
            wchar_t name[FLEN];
            int i;
            wcscpy(name, F[0].buf);
            wtrim(name);
            if ((i = find_tool(name)) >= 0 && !*F[1].buf && !*F[2].buf && !*F[3].buf) {
                wcsncpy(orig, tools[i].name, FLEN - 1);
                fill_fields(F, i);
                swprintf(status, FLEN, L"  '%ls' existe déjà : modification", orig);
                save = 0;
            }
        }
        if (next && foc < NF - 1) foc++;
        if (prev && foc > 0) foc--;
        if (save) {
            int rc = apply_tool(orig, F, status);
            if (rc < 0) { foc = 0; continue; }
            wcscpy(done, F[0].buf);
            wtrim(done);
            wcscpy(msg, status);
            return 1;
        }
    }
}

/* ------------------------------------------------- hashtags / aide --- */

/* liste des hashtags ; renvoie l'index choisi dans tagc ou -1 */
static int run_tags(void)
{
    int sel = 0, top = 0, r, h, y, vis;
    wint_t k;
    wchar_t buf[FLEN];
    curs_set(0);
    for (;;) {
        h = getmaxy(stdscr);
        erase();
        pick_art(h, 8);
        y = draw_header(h);
        swprintf(buf, FLEN, L"  > HASHTAGS : (%d)", ntagc);
        put(y, 0, buf, -1, C_HI);
        y += 2;
        vis = h - y - 2 > 0 ? h - y - 2 : 1;
        if (sel < top) top = sel;
        else if (sel >= top + vis) top = sel - vis + 1;
        if (!ntagc)
            put(y, 2, L"[x] aucun hashtag : ^E sur une commande pour en ajouter", -1, C_TXT);
        for (int i = top; i < ntagc && i < top + vis; i++, y++) {
            int on = i == sel, x, n = 0;
            x = put(y, 0, on ? L" ➤ " : L"   ", -1, C_HI);
            swprintf(buf, FLEN, L"#%ls", tagc[i].tag);
            x = put(y, x, buf, -1, on ? (C_HI | A_REVERSE) : C_HI);
            swprintf(buf, FLEN, L" (%d)  ", tagc[i].n);
            x = put(y, x, buf, -1, C_TXT);
            buf[0] = 0;
            for (int t = 0; t < ntools && n >= 0; t++)
                for (int j = 0; j < tools[t].ntags && n >= 0; j++)
                    if (!wcscmp(tools[t].tags[j], tagc[i].tag)) {
                        int m = swprintf(buf + n, FLEN - n, L"%ls%ls", n ? L", " : L"", tools[t].name);
                        n = m < 0 ? -1 : n + m;
                    }
            put(y, x, buf, -1, C_DARK);
        }
        draw_footer(NULL, L" ↑↓ naviguer   ⏎ filtrer la liste avec ce #tag   Échap retour");
        refresh();
        r = get_wch(&k);
        if (r == ERR) continue;
        if (r == OK) {
            if (k == 27 || k == 3 || k == 0x14) break;
            if ((k == L'\r' || k == L'\n') && ntagc) { curs_set(1); return sel; }
            continue;
        }
        switch (k) {
        case KEY_UP:    if (sel > 0) sel--; break;
        case KEY_DOWN:  if (sel < ntagc - 1) sel++; break;
        case KEY_PPAGE: sel = sel > vis ? sel - vis : 0; break;
        case KEY_NPAGE: sel = sel + vis < ntagc ? sel + vis : (ntagc ? ntagc - 1 : 0); break;
        case KEY_HOME:  sel = 0; break;
        case KEY_END:   sel = ntagc ? ntagc - 1 : 0; break;
        case KEY_ENTER: if (ntagc) { curs_set(1); return sel; } break;
        case KEY_F(4):  curs_set(1); return -1;
        }
    }
    curs_set(1);
    return -1;
}

static void run_help(void)
{
    wchar_t db[FLEN], ar[FLEN];
    swprintf(db, FLEN, L"      %s", db_path);
    swprintf(ar, FLEN, L"      %s  (ascii art du haut)", art_path);
    const wchar_t *lines[] = {
        L"  > AIDE : tool",
        L"",
        L"  [$] tool               ouvre la liste, tout se gère depuis là",
        L"  [$] tool <mots>        ouvre la liste avec la recherche déjà remplie",
        L"",
        L"  > RECHERCHE",
        L"",
        L"      mots               cherche dans le nom, la description et les tags",
        L"      #tag               ne garde que ce hashtag (#os = #osint)",
        L"      combine            tout doit correspondre : \"#osint ip\", \"#exploit #vuln\"",
        L"",
        L"  > DANS LA LISTE",
        L"",
        L"      ⏎ / double-clic    choisir : lance directement la commande",
        L"      ^A  F2  Inser      ajouter une commande",
        L"      ^E  F3             modifier la commande sélectionnée (nom, description, tags, commande)",
        L"      ^D  F8  Suppr      supprimer la commande sélectionnée (confirmation o/n)",
        L"      ^T  F4             liste des hashtags (⏎ = filtrer avec)",
        L"      ↑ ↓ / molette      naviguer           PgUp PgDn   page",
        L"      Tab                compléter le nom / un #tag",
        L"      ^W / ^U            effacer un mot / toute la recherche",
        L"      F1                 cette aide         Échap / ^C  quitter",
        L"",
        L"  > DANS LE FORMULAIRE",
        L"",
        L"      ↑ ↓ / ⏎ / Tab      champ suivant / précédent",
        L"      ^S / ⏎ (dernier)   enregistrer        Échap       annuler",
        L"",
        L"  > FICHIERS",
        L"",
        db, ar,
    };
    int n = sizeof lines / sizeof *lines, top = 0, r, h, y, avail;
    wint_t k;
    curs_set(0);
    for (;;) {
        h = getmaxy(stdscr);
        erase();
        pick_art(h, n + 4);
        y = draw_header(h);
        avail = h - y - 2 > 0 ? h - y - 2 : 1;
        if (top > n - avail) top = n - avail;
        if (top < 0) top = 0;
        for (int i = top; i < n && y < h - 2; i++)
            put(y++, 0, lines[i], -1, wcsncmp(lines[i], L"  >", 3) ? C_TXT : C_HI);
        draw_footer(NULL, n > avail ? L" ↑↓ défiler   autre touche : retour" : L" une touche : retour");
        refresh();
        r = get_wch(&k);
        if (r == ERR) continue;
        if (r == KEY_CODE_YES && (k == KEY_RESIZE)) continue;
        if (r == KEY_CODE_YES && k == KEY_UP) { top--; continue; }
        if (r == KEY_CODE_YES && k == KEY_DOWN) { top++; continue; }
        break;
    }
    curs_set(1);
}

/* ----------------------------------------------------- boucle liste --- */

static void do_form(UI *u, int idx, const wchar_t *init)
{
    wchar_t done[FLEN];
    u->status[0] = 0;
    if (!run_form(idx, init, done, u->status)) {
        wcscpy(u->status, L"  [x] annulé");
        return;
    }
    wcscpy(u->focus, done);
    if (!*u->status)
        swprintf(u->status, FLEN, L"  [+] '%ls' %ls", done, idx >= 0 ? L"modifié" : L"enregistré");
}

static const wchar_t *run_list(const wchar_t *initial)
{
    UI u = { 0 };
    wint_t k;
    int r;
    MEVENT ev;
    wcsncpy(u.query, initial, FLEN - 1);

    start_tui();
    mousemask(ALL_MOUSE_EVENTS, NULL);
    mouseinterval(0);
    for (;;) {
        int act = 0;                /* 1 ajouter 2 modifier 3 supprimer 4 tags 5 aide */
        draw_list(&u);
        r = get_wch(&k);
        if (r == ERR || (r == KEY_CODE_YES && k == KEY_RESIZE)) continue;

        if (u.confirm) {                            /* suppression : o/n */
            int i;
            u.confirm = 0;
            if (r == OK && k && wcschr(L"oOyY", k) && (i = find_tool(u.del)) >= 0) {
                remove_tool(i);
                if (save_db()) swprintf(u.status, FLEN, L"  [x] impossible d'écrire %s", db_path);
                else swprintf(u.status, FLEN, L"  [-] '%ls' supprimé", u.del);
            } else {
                wcscpy(u.status, L"  [x] suppression annulée");
            }
            continue;
        }
        u.status[0] = 0;

        if (r == OK) {
            if (k == 27 || k == 3) break;
            if (k == L'\r' || k == L'\n') {
                if (u.nres) { endwin(); return tools[u.res[u.sel]].name; }
                continue;
            }
            if (k == 0x01) act = 1;                                    /* ^A */
            else if (k == 0x05) act = 2;                               /* ^E */
            else if (k == 0x04) act = 3;                               /* ^D */
            else if (k == 0x14) act = 4;                               /* ^T */
            else if (k == 0x10) { if (u.sel > 0) u.sel--; }            /* ^P */
            else if (k == 0x0e) { if (u.sel < u.nres - 1) u.sel++; }   /* ^N */
            else if (k == L'\t') {
                wchar_t done[FLEN];
                if (complete_query(&u, done, FLEN)) wcscpy(u.query, done);
                u.sel = 0;
            } else {
                query_edit(u.query, k);
                u.sel = 0;
            }
        } else switch (k) {
        case KEY_UP:    if (u.sel > 0) u.sel--; break;
        case KEY_DOWN:  if (u.sel < u.nres - 1) u.sel++; break;
        case KEY_PPAGE: u.sel = u.sel > u.vis ? u.sel - u.vis : 0; break;
        case KEY_NPAGE: u.sel = u.sel + u.vis < u.nres ? u.sel + u.vis : (u.nres ? u.nres - 1 : 0); break;
        case KEY_HOME:  u.sel = 0; break;
        case KEY_END:   u.sel = u.nres ? u.nres - 1 : 0; break;
        case KEY_ENTER:
            if (u.nres) { endwin(); return tools[u.res[u.sel]].name; }
            break;
        case KEY_BACKSPACE: query_edit(u.query, 0x7f); u.sel = 0; break;
        case KEY_F(1):  act = 5; break;
        case KEY_F(2): case KEY_IC: act = 1; break;
        case KEY_F(3):  act = 2; break;
        case KEY_F(4):  act = 4; break;
        case KEY_F(8): case KEY_DC: act = 3; break;
        case KEY_MOUSE:
            if (getmouse(&ev) != OK) break;
            if (ev.bstate & BUTTON4_PRESSED) { if (u.sel > 0) u.sel--; }
            else if (ev.bstate & BUTTON5_PRESSED) { if (u.sel < u.nres - 1) u.sel++; }
            else if (ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED)) {
                for (int i = 0; i < u.nitems; i++) {
                    if (ev.y < u.item_y[i] || ev.y >= u.item_y[i] + 2) continue;
                    if (u.item_i[i] == u.sel || (ev.bstate & BUTTON1_DOUBLE_CLICKED)) {
                        endwin();
                        return tools[u.res[u.item_i[i]]].name;
                    }
                    u.sel = u.item_i[i];
                }
            }
            break;
        }

        switch (act) {
        case 1: {                       /* la recherche sert de nom si elle en est un */
            wchar_t nm[FLEN];
            wcscpy(nm, u.query);
            wtrim(nm);
            do_form(&u, -1, valid_name(nm) && find_tool(nm) < 0 ? nm : L"");
            break;
        }
        case 2:
            if (u.nres) do_form(&u, u.res[u.sel], NULL);
            else wcscpy(u.status, L"  [x] aucune commande sélectionnée");
            break;
        case 3:
            if (!u.nres) { wcscpy(u.status, L"  [x] aucune commande sélectionnée"); break; }
            wcsncpy(u.del, tools[u.res[u.sel]].name, FLEN - 1);
            swprintf(u.status, FLEN, L"  [?] supprimer '%ls' ? (o/n)", u.del);
            u.confirm = 1;
            break;
        case 4: {
            int t = run_tags();
            size_t n = wcslen(u.query);
            if (t < 0 || n + WLEN + 4 >= FLEN) break;
            if (n && u.query[n - 1] != L' ') u.query[n++] = L' ';
            swprintf(u.query + n, FLEN - n, L"#%ls ", tagc[t].tag);
            u.sel = 0;
            break;
        }
        case 5:
            run_help();
            break;
        }
    }
    endwin();
    return NULL;
}

/* -------------------------------------------------------- modes texte --- */

static void print_header(void)
{
    printf(RED);
    for (int i = 0; i < nart; i++) printf("%ls\n", art[i]);
    printf("\n" DRED "%ls" RED "\n", SEP);
}

static int cmd_ls(void)
{
    qsort(tools, ntools, sizeof *tools, cmp_tool);
    print_header();
    printf("\n  > LISTE DES COMMANDES AJOUTÉES : (%d)\n\n", ntools);
    for (int i = 0; i < ntools; i++) {
        printf("  [$] %ls\n", tools[i].name);
        printf(DRED "      └── %ls" RED "\n\n", tools[i].desc);
    }
    printf(DRED "%ls" RESET "\n", SEP);
    return 0;
}
/* pour la completion Tab de bash (tool.sh) */
static int cmd_names(void)
{
    for (int i = 0; i < ntools; i++) printf("%ls\n", tools[i].name);
    return 0;
}

static int cmd_tags(const char *name)
{
    if (name) {
        wchar_t *n = mb2w(name);
        int i = find_tool(n);
        free(n);
        if (i >= 0) for (int j = 0; j < tools[i].ntags; j++) printf("%ls\n", tools[i].tags[j]);
        return 0;
    }
    for (int i = 0; i < ntagc; i++) printf("%ls\n", tagc[i].tag);
    return 0;
}

/* lu par tool.sh : alias des commandes ajoutees avec une commande a executer */
static int cmd_aliases(void)
{
    for (int i = 0; i < ntools; i++) {
        if (!*tools[i].run || !valid_name(tools[i].name)) continue;
        /* nom == commande : un alias s'appellerait lui-meme et ecraserait l'alias/commande existant */
        if (!wcscmp(tools[i].name, tools[i].run)) continue;
        printf("alias %ls='", tools[i].name);
        for (wchar_t *p = tools[i].run; *p; p++)
            if (*p == L'\'') printf("'\\''");
            else printf("%lc", *p);
        printf("'\n");
    }
    return 0;
}


/* ---------------------------------------------------------------- main --- */

int main(int argc, char **argv)
{
    const char *out = NULL;
    setlocale(LC_ALL, "");
    init_paths();
    load_db();
    load_art();
    argv++; argc--;

    if (argc >= 2 && !strcmp(argv[0], "--out")) { out = argv[1]; argv += 2; argc -= 2; }
    if (argc) {
        const char *c = argv[0];
        if (!strcmp(c, "--aliases")) return cmd_aliases();
        if (!strcmp(c, "--names")) return cmd_names();
        if (!strcmp(c, "--tags")) return cmd_tags(argc > 1 ? argv[1] : NULL);
    }
    if (!isatty(0) || !isatty(1)) return cmd_ls();

    /* tool <mots> : recherche pre-remplie */
    char q[FLEN * 4] = "";
    for (int i = 0; i < argc; i++) {
        strncat(q, argv[i], sizeof q - strlen(q) - 2);
        strcat(q, " ");
    }
    wchar_t *wq = mb2w(q);
    const wchar_t *choice = run_list(wq);
    free(wq);
    printf(RESET);
    fflush(stdout);
    if (choice) {
        char mb[FLEN * 4];
        int idx = find_tool(choice);
        const wchar_t *run = (idx >= 0 && *tools[idx].run) ? tools[idx].run : choice;
        snprintf(mb, sizeof mb, "%ls", run);
        if (out) {           /* tool.sh : execute dans le shell courant (cd, env...) */
            FILE *f = fopen(out, "w");
            if (!f) { perror(out); return 1; }
            fputs(mb, f);
            fclose(f);
        } else {             /* binaire seul : lance la commande directement */
            printf(RED "%s" RESET "\n", mb);
            fflush(stdout);
            int rc = system(mb);
            return rc == -1 ? 1 : WEXITSTATUS(rc);
        }
    }
    return 0;
}
