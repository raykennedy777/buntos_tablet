/* GTK 3 module: Electron apps (44 and later) take the symbols of their window buttons from the icon theme.
   Give them the coloured ones of the theme buntOS-buttons. Other GTK 3 programs keep their icons.
   GTK 3 loads it through GTK_MODULES=buntos-electron-buttons. Declared by hand: no GTK headers are needed to build it. */
#include <string.h>
#include <unistd.h>

extern void *gtk_settings_get_default(void);
extern void g_object_set(void *, const char *, ...);

int gtk_module_init(int *argc, char ***argv) {
    static const char *const marks[] = {"/resources/app.asar", "/resources/app", "/resources/default_app.asar"};
    char path[4096];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 40);
    if (n <= 0)
        return 0;
    path[n] = 0;
    char *end = strrchr(path, '/');
    if (!end)
        return 0;
    for (unsigned i = 0; i < sizeof marks / sizeof *marks; i++) {
        strcpy(end, marks[i]);
        if (access(path, F_OK) == 0) {
            void *settings = gtk_settings_get_default();
            if (settings)
                g_object_set(settings, "gtk-icon-theme-name", "buntOS-buttons", (void *)0);
            break;
        }
    }
    return 0;
}
