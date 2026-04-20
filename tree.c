// tree.c — Tree object serialization and construction
//
// PROVIDED functions: get_file_mode, tree_parse, tree_serialize
// TODO functions:     tree_from_index
//
// Binary tree format (per entry, concatenated with no separators):
//   "<mode-as-ascii-octal> <n>\0<32-byte-binary-hash>"
//
// Example single entry (conceptual):
//   "100644 hello.txt\0" followed by 32 raw bytes of SHA-256

#include "tree.h"
#include "index.h"
#include "pes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

// ─── Mode Constants ─────────────────────────────────────────────────────────

#define MODE_FILE      0100644
#define MODE_EXEC      0100755
#define MODE_DIR       0040000

// ─── PROVIDED ───────────────────────────────────────────────────────────────

// Determine the object mode for a filesystem path.
uint32_t get_file_mode(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return 0;

    if (S_ISDIR(st.st_mode))  return MODE_DIR;
    if (st.st_mode & S_IXUSR) return MODE_EXEC;
    return MODE_FILE;
}

// Parse binary tree data into a Tree struct safely.
// Returns 0 on success, -1 on parse error.
int tree_parse(const void *data, size_t len, Tree *tree_out) {
    tree_out->count = 0;
    const uint8_t *ptr = (const uint8_t *)data;
    const uint8_t *end = ptr + len;

    while (ptr < end && tree_out->count < MAX_TREE_ENTRIES) {
        TreeEntry *entry = &tree_out->entries[tree_out->count];

        // 1. Safely find the space character for the mode
        const uint8_t *space = memchr(ptr, ' ', end - ptr);
        if (!space) return -1;

        // Parse mode into an isolated buffer
        char mode_str[16] = {0};
        size_t mode_len = space - ptr;
        if (mode_len >= sizeof(mode_str)) return -1;
        memcpy(mode_str, ptr, mode_len);
        entry->mode = strtol(mode_str, NULL, 8);

        ptr = space + 1;

        // 2. Safely find the null terminator for the name
        const uint8_t *null_byte = memchr(ptr, '\0', end - ptr);
        if (!null_byte) return -1;

        size_t name_len = null_byte - ptr;
        if (name_len >= sizeof(entry->name)) return -1;
        memcpy(entry->name, ptr, name_len);
        entry->name[name_len] = '\0';

        ptr = null_byte + 1;

        // 3. Read the 32-byte binary hash
        if (ptr + HASH_SIZE > end) return -1; 
        memcpy(entry->hash.hash, ptr, HASH_SIZE);
        ptr += HASH_SIZE;

        tree_out->count++;
    }
    return 0;
}

// Helper for qsort to ensure consistent tree hashing
static int compare_tree_entries(const void *a, const void *b) {
    return strcmp(((const TreeEntry *)a)->name, ((const TreeEntry *)b)->name);
}

// Serialize a Tree struct into binary format for storage.
// Caller must free(*data_out).
// Returns 0 on success, -1 on error.
int tree_serialize(const Tree *tree, void **data_out, size_t *len_out) {
    size_t max_size = tree->count * 296; 
    uint8_t *buffer = malloc(max_size);
    if (!buffer) return -1;

    Tree sorted_tree = *tree;
    qsort(sorted_tree.entries, sorted_tree.count, sizeof(TreeEntry), compare_tree_entries);

    size_t offset = 0;
    for (int i = 0; i < sorted_tree.count; i++) {
        const TreeEntry *entry = &sorted_tree.entries[i];
        
        int written = sprintf((char *)buffer + offset, "%o %s", entry->mode, entry->name);
        offset += written + 1;
        
        memcpy(buffer + offset, entry->hash.hash, HASH_SIZE);
        offset += HASH_SIZE;
    }

    *data_out = buffer;
    *len_out = offset;
    return 0;
}

// ─── TODO: Implement these ──────────────────────────────────────────────────

// Helper function: recursively write trees for a subset of index entries
static int write_tree_level(const IndexEntry *entries, int count, int depth, ObjectID *id_out) {
    Tree tree = {0};
    int tree_count = 0;
    
    int i = 0;
    while (i < count && tree_count < MAX_TREE_ENTRIES) {
        const IndexEntry *entry = &entries[i];
        const char *path = entry->path;
        
        // Find the next slash after the current depth
        int slash_count = 0;
        const char *ptr = path;
        while (*ptr && slash_count < depth) {
            if (*ptr == '/') slash_count++;
            ptr++;
        }
        
        const char *name_start = ptr;
        const char *slash = strchr(name_start, '/');
        
        if (!slash) {
            // This is a file at the current depth
            TreeEntry *tree_entry = &tree.entries[tree_count];
            tree_entry->mode = entry->mode;
            tree_entry->hash = entry->hash;
            
            strncpy(tree_entry->name, name_start, sizeof(tree_entry->name) - 1);
            tree_entry->name[sizeof(tree_entry->name) - 1] = '\0';
            
            tree_count++;
            i++;
        } else {
            // This is a subdirectory
            size_t subdir_name_len = slash - name_start;
            char subdir_prefix[512];
            strncpy(subdir_prefix, path, ptr - path + subdir_name_len);
            subdir_prefix[ptr - path + subdir_name_len] = '\0';
            
            int j = i;
            int subdir_entries = 0;
            while (j < count) {
                const IndexEntry *next_entry = &entries[j];
                if (strncmp(next_entry->path, subdir_prefix, strlen(subdir_prefix)) == 0) {
                    if (next_entry->path[strlen(subdir_prefix)] == '/' || 
                        strlen(next_entry->path) == strlen(subdir_prefix)) {
                        subdir_entries++;
                        j++;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
            
            IndexEntry subdir_entries_array[1024];
            for (int k = i; k < i + subdir_entries; k++) {
                subdir_entries_array[k - i] = entries[k];
            }
            
            ObjectID subtree_id;
            if (write_tree_level(subdir_entries_array, subdir_entries, depth + 1, &subtree_id) < 0) {
                return -1;
            }
            
            TreeEntry *tree_entry = &tree.entries[tree_count];
            tree_entry->mode = MODE_DIR;
            tree_entry->hash = subtree_id;
            strncpy(tree_entry->name, name_start, subdir_name_len);
            tree_entry->name[subdir_name_len] = '\0';
            
            tree_count++;
            i = i + subdir_entries;
        }
    }
    
    tree.count = tree_count;
    
    void *tree_data;
    size_t tree_size;
    if (tree_serialize(&tree, &tree_data, &tree_size) < 0) {
        return -1;
    }
    
    if (object_write(OBJ_TREE, tree_data, tree_size, id_out) < 0) {
        free(tree_data);
        return -1;
    }
    
    free(tree_data);
    return 0;
}

int tree_from_index(ObjectID *id_out) {
    Index index;
    if (index_load(&index) < 0) {
        return -1;
    }
    
    if (index.count == 0) {
        Tree empty_tree = {0};
        void *tree_data;
        size_t tree_size;
        if (tree_serialize(&empty_tree, &tree_data, &tree_size) < 0) {
            return -1;
        }
        
        int ret = object_write(OBJ_TREE, tree_data, tree_size, id_out);
        free(tree_data);
        return ret;
    }
    
    // Sort index entries by path
    for (int i = 0; i < index.count - 1; i++) {
        for (int j = 0; j < index.count - 1 - i; j++) {
            if (strcmp(index.entries[j].path, index.entries[j + 1].path) > 0) {
                IndexEntry temp = index.entries[j];
                index.entries[j] = index.entries[j + 1];
                index.entries[j + 1] = temp;
            }
        }
    }
    
    return write_tree_level(index.entries, index.count, 0, id_out);
}
