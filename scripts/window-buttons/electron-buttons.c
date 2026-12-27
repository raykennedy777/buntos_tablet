/* GTK 3 module: Electron apps (44 and later) take the symbols of their window buttons from the icon theme.
   Give them the coloured ones. Other GTK 3 apps keep their icons. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
extern void *gtk_settings_get_default(void);
extern void g_object_set(void *, const char *, ...);
int gtk_module_init(int *argc, char ***argv) {
    char p[4096]; ssize_t n = readlink("/proc/self/exe", p, sizeof p - 40);
    if (n <= 0) return 0;
    p[n] = 0; char *s = strrchr(p, '/'); if (!s) return 0;
    strcpy(s, "/resources/app.asar"); int e = access(p, F_OK) == 0;
    if (!e) { strcpy(s, "/resources/app"); e = access(p, F_OK) == 0; }
    void *g = e ? gtk_settings_get_default() : 0;
    if (g) g_object_set(g, "gtk-icon-theme-name", "buntOS-buttons", (void *)0);
    fprintf(stderr, "buntos-buttons: electron=%d settings=%d\n", e, g != 0);
    return 0;
}
