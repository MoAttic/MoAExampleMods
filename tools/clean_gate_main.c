/* clean_gate <repository>: judges every tracked file and every file that git would add. */
#include <stdio.h>
#include <sys/stat.h>

#include "clean_gate.h"
#include "core/image.h"

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "clean_gate: %s\n", fail_message);
        return 2;
    }
    NEED(count == 2 && !strchr(arguments[1], '\''), "usage: clean_gate <repository>");
    FILE *names = popen(text("git -C '%s' ls-files -z --cached --others --exclude-standard", arguments[1]), "r");
    NEED(names, "git cannot be asked for the files of %s", arguments[1]);
    char name[4096];
    size_t size = 0, files = 0, found = 0;
    for (int letter; (letter = getc(names)) != EOF;) {
        NEED(size < sizeof name, "a path of the repository is too long");
        name[size++] = (char)letter;
        if (letter) {
            continue;
        }
        size = 0;
        const char *path = text("%s/%s", arguments[1], name), *why = nullptr;
        struct stat facts;
        if (lstat(path, &facts)) {
            continue; /* a deleted file that git still lists */
        }
        if (S_ISLNK(facts.st_mode)) {
            why = "a symbolic link";
        } else if (S_ISREG(facts.st_mode)) {
            why = gate_judge(name, read_file(path));
        }
        files++;
        if (why) {
            printf("%s: %s\n", name, why);
            found++;
        }
    }
    NEED(!pclose(names) && files, "git lists no files of %s", arguments[1]);
    printf("clean_gate: %zu files, %zu findings\n", files, found);
    mem_free_all();
    return found != 0;
}
