#include "pes.h"
#include <sys/stat.h>
#include "tree.h"
#include "index.h"
#include "commit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Forward declarations
void cmd_init(void);
void cmd_add(int argc, char *argv[]);
void cmd_status(void);
void cmd_commit(int argc, char *argv[]);
void cmd_log(void);

// Usage: pes init
void cmd_init(void) {
    mkdir(PES_DIR, 0755);
    mkdir(OBJECTS_DIR, 0755);
    mkdir(".pes/refs", 0755);
    mkdir(REFS_DIR, 0755);
    
    FILE *fp = fopen(HEAD_FILE, "w");
    if (fp) {
        fprintf(fp, "ref: refs/heads/main\n");
        fclose(fp);
    }
    
    printf("Initialized empty PES repository in %s/\n", PES_DIR);
}

// Usage: pes add <file>...
void cmd_add(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: pes add <file>...\n");
        return;
    }
    Index index;
    if (index_load(&index) != 0) {
        fprintf(stderr, "error: failed to load index\n");
        return;
    }
    for (int i = 2; i < argc; i++) {
        if (index_add(&index, argv[i]) != 0) {
            fprintf(stderr, "error: failed to add '%s'\n", argv[i]);
        }
    }
    if (index_save(&index) != 0) {
        fprintf(stderr, "error: failed to save index\n");
        return;
    }
}

// Usage: pes status
void cmd_status(void) {
    Index index;
    if (index_load(&index) != 0) {
        fprintf(stderr, "error: failed to load index\n");
        return;
    }
    index_status(&index);
}

// Usage: pes commit -m <message>
void cmd_commit(int argc, char *argv[]) {
    if (argc < 4 || strcmp(argv[2], "-m") != 0) {
        fprintf(stderr, "error: commit requires a message (-m \"message\")\n");
        return;
    }
    const char *message = argv[3];
    
    ObjectID commit_id;
    if (commit_create(message, &commit_id) != 0) {
        fprintf(stderr, "error: commit failed\n");
        return;
    }
    
    char hex[HASH_HEX_SIZE + 1];
    hash_to_hex(&commit_id, hex);
    printf("[main %s] %s\n", hex, message);
}

// Callback for commit_walk used by cmd_log.
static void print_commit(const ObjectID *id, const Commit *commit, void *ctx) {
    (void)ctx;
    char hex[HASH_HEX_SIZE + 1];
    hash_to_hex(id, hex);
    printf("commit %s\n", hex);
    printf("Author: %s\n", commit->author);
    printf("Date:   %llu\n", (unsigned long long)commit->timestamp);
    printf("\n    %s\n\n", commit->message);
}

// Usage: pes log
void cmd_log(void) {
    if (commit_walk(print_commit, NULL) != 0) {
        fprintf(stderr, "error: failed to walk commits\n");
    }
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: pes <command> [args]\n");
        return 1;
    }
    
    const char *cmd = argv[1];
    
    if (strcmp(cmd, "init") == 0) {
        cmd_init();
    } else if (strcmp(cmd, "add") == 0) {
        cmd_add(argc, argv);
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else if (strcmp(cmd, "commit") == 0) {
        cmd_commit(argc, argv);
    } else if (strcmp(cmd, "log") == 0) {
        cmd_log();
    } else {
        fprintf(stderr, "Unknown command: %s\n", cmd);
        return 1;
    }
    
    return 0;
}
