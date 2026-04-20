// commit.c — Commit object creation and history

#include "commit.h"
#include "tree.h"
#include "index.h"
#include "pes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

int object_write(ObjectType type, const void *data, size_t len, ObjectID *id_out);
int object_read(const ObjectID *id, ObjectType *type_out, void **data_out, size_t *len_out);

// ─── PROVIDED ────────────────────────────────────────────────────────────────

int commit_parse(const void *data, size_t len, Commit *commit_out) {
    (void)len;
    const char *p = (const char *)data;
    char hex[HASH_HEX_SIZE + 1];
    
    if (sscanf(p, "tree %64s\n", hex) != 1) return -1;
    if (hex_to_hash(hex, &commit_out->tree) != 0) return -1;
    p = strchr(p, '\n') + 1;
    
    if (strncmp(p, "parent ", 7) == 0) {
        if (sscanf(p, "parent %64s\n", hex) != 1) return -1;
        if (hex_to_hash(hex, &commit_out->parent) != 0) return -1;
        commit_out->has_parent = 1;
        p = strchr(p, '\n') + 1;
    } else {
        commit_out->has_parent = 0;
    }
    
    char author_buf[256];
    uint64_t ts;
    if (sscanf(p, "author %255[^\n]\n", author_buf) != 1) return -1;
    
    char *last_space = strrchr(author_buf, ' ');
    if (!last_space) return -1;
    ts = (uint64_t)strtoull(last_space + 1, NULL, 10);
    *last_space = '\0';
    snprintf(commit_out->author, sizeof(commit_out->author), "%s", author_buf);
    commit_out->timestamp = ts;
    p = strchr(p, '\n') + 1;
    
    p = strchr(p, '\n') + 1;
    p = strchr(p, '\n') + 1;
    
    snprintf(commit_out->message, sizeof(commit_out->message), "%s", p);
    return 0;
}

int commit_serialize(const Commit *commit, void **data_out, size_t *len_out) {
    char tree_hex[HASH_HEX_SIZE + 1];
    char parent_hex[HASH_HEX_SIZE + 1];
    hash_to_hex(&commit->tree, tree_hex);
    
    char buf[8192];
    int n = 0;
    n += snprintf(buf + n, sizeof(buf) - n, "tree %s\n", tree_hex);
    
    if (commit->has_parent) {
        hash_to_hex(&commit->parent, parent_hex);
        n += snprintf(buf + n, sizeof(buf) - n, "parent %s\n", parent_hex);
    }
    
    n += snprintf(buf + n, sizeof(buf) - n,
                  "author %s %" PRIu64 "\n"
                  "committer %s %" PRIu64 "\n"
                  "\n"
                  "%s",
                  commit->author, commit->timestamp,
                  commit->author, commit->timestamp,
                  commit->message);
    
    *data_out = malloc(n + 1);
    if (!*data_out) return -1;
    memcpy(*data_out, buf, n + 1);
    *len_out = (size_t)n;
    return 0;
}

int head_read(ObjectID *id_out) {
    FILE *fp = fopen(HEAD_FILE, "r");
    if (!fp) {
        memset(id_out->hash, 0, HASH_SIZE);
        return 0;
    }
    
    char line[512];
    if (!fgets(line, sizeof(line), fp)) {
        fclose(fp);
        memset(id_out->hash, 0, HASH_SIZE);
        return 0;
    }
    
    fclose(fp);
    line[strcspn(line, "\n")] = '\0';
    
    if (strncmp(line, "ref: ", 5) == 0) {
        const char *branch_path = line + 5;
        fp = fopen(branch_path, "r");
        if (!fp) {
            memset(id_out->hash, 0, HASH_SIZE);
            return 0;
        }
        
        if (!fgets(line, sizeof(line), fp)) {
            fclose(fp);
            memset(id_out->hash, 0, HASH_SIZE);
            return 0;
        }
        
        fclose(fp);
        line[strcspn(line, "\n")] = '\0';
    }
    
    if (hex_to_hash(line, id_out) != 0) {
        memset(id_out->hash, 0, HASH_SIZE);
        return 0;
    }
    
    return 0;
}

int head_update(const ObjectID *commit_id) {
    mkdir(".pes/refs", 0755);
    mkdir(".pes/refs/heads", 0755);
    char hex[HASH_HEX_SIZE + 1];
    hash_to_hex(commit_id, hex);
    FILE *f = fopen(".pes/refs/heads/main", "w");
    if (!f) return -1;
    fprintf(f, "%s\n", hex);
    fclose(f);
    return 0;
}

int commit_walk(commit_walk_fn callback, void *ctx) {
    ObjectID current_id;
    if (head_read(&current_id) < 0) return -1;
    
    int is_zero = 1;
    for (int i = 0; i < HASH_SIZE; i++) {
        if (current_id.hash[i] != 0) {
            is_zero = 0;
            break;
        }
    }
    
    if (is_zero) return 0;
    
    while (1) {
        ObjectType type;
        void *data;
        size_t len;
        if (object_read(&current_id, &type, &data, &len) < 0) break;
        
        Commit commit;
        if (commit_parse(data, len, &commit) < 0) {
            free(data);
            break;
        }
        
        free(data);
        
        callback(&current_id, &commit, ctx);
        
        if (!commit.has_parent) break;
        current_id = commit.parent;
    }
    
    return 0;
}

// ─── TODO: Implement these ───────────────────────────────────────────────────

int commit_create(const char *message, ObjectID *commit_id_out) {
    ObjectID tree_id;
    if (tree_from_index(&tree_id) < 0) {
        return -1;
    }
    
    ObjectID parent_id;
    if (head_read(&parent_id) < 0) {
        return -1;
    }
    
    int has_parent = 0;
    for (int i = 0; i < HASH_SIZE; i++) {
        if (parent_id.hash[i] != 0) {
            has_parent = 1;
            break;
        }
    }
    
    Commit commit = {0};
    commit.tree = tree_id;
    if (has_parent) {
        commit.parent = parent_id;
        commit.has_parent = 1;
    }
    
    const char *author_str = pes_author();
    snprintf(commit.author, sizeof(commit.author), "%s", author_str);
    commit.timestamp = (uint64_t)time(NULL);
    snprintf(commit.message, sizeof(commit.message), "%s", message);
    
    void *commit_data;
    size_t commit_size;
    if (commit_serialize(&commit, &commit_data, &commit_size) < 0) {
        return -1;
    }
    
    if (object_write(OBJ_COMMIT, commit_data, commit_size, commit_id_out) < 0) {
        free(commit_data);
        return -1;
    }
    
    free(commit_data);
    
    if (head_update(commit_id_out) < 0) {
        return -1;
    }
    
    return 0;
}
