// index.c — Staging area (index) file management
//
// The index is a text file (.pes/index) that tracks staged files.
// Format: MODE HASH MTIME SIZE PATH
//
// PROVIDED functions: index_find, index_status, index_remove
// TODO functions:     index_load, index_save, index_add

#include "index.h"
#include "pes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

// ─── PROVIDED ────────────────────────────────────────────────────────────────

// Find an entry by path in the index.
// Returns pointer to the entry, or NULL if not found.
IndexEntry* index_find(Index *index, const char *path) {
    for (int i = 0; i < index->count; i++) {
        if (strcmp(index->entries[i].path, path) == 0) {
            return &index->entries[i];
        }
    }
    return NULL;
}

// Remove a file from the index (unstage it).
int index_remove(Index *index, const char *path) {
    IndexEntry *entry = index_find(index, path);
    if (!entry) return -1;
    
    int idx = entry - index->entries;
    for (int i = idx; i < index->count - 1; i++) {
        index->entries[i] = index->entries[i + 1];
    }
    index->count--;
    return 0;
}

// Print the status of the working directory compared to the index and HEAD.
int index_status(const Index *index) {
    printf("Staged changes:\n");
    int has_staged = 0;
    for (int i = 0; i < index->count; i++) {
        printf("  staged:     %s\n", index->entries[i].path);
        has_staged = 1;
    }
    if (!has_staged) printf("  (nothing to show)\n");
    
    printf("\nUnstaged changes:\n");
    printf("  (not implemented)\n");
    
    printf("\nUntracked files:\n");
    printf("  (not implemented)\n");
    
    return 0;
}

// ─── TODO: Implement these ───────────────────────────────────────────────────

// Load the index from .pes/index into memory.
// If the file does not exist, initializes an empty index.
// Returns 0 on success, -1 on error.
int index_load(Index *index) {
    index->count = 0;
    
    FILE *fp = fopen(INDEX_FILE, "r");
    if (!fp) {
        // File doesn't exist yet - that's okay, return empty index
        return 0;
    }
    
    char line[1024];
    while (fgets(line, sizeof(line), fp) && index->count < MAX_INDEX_ENTRIES) {
        // Parse line: MODE HASH MTIME SIZE PATH
        IndexEntry *entry = &index->entries[index->count];
        
        // Remove trailing newline
        line[strcspn(line, "\n")] = '\0';
        
        // Parse the line
        char hash_hex[HASH_HEX_SIZE + 1];
        int parsed = sscanf(line, "%o %64s %lu %u %511s",
                           &entry->mode,
                           hash_hex,
                           &entry->mtime_sec,
                           &entry->size,
                           entry->path);
        
        if (parsed != 5) continue;
        
        // Convert hex hash to binary
        if (hex_to_hash(hash_hex, &entry->hash) < 0) continue;
        
        index->count++;
    }
    
    fclose(fp);
    return 0;
}

// Save the index to .pes/index using atomic write (temp file + rename).
// Returns 0 on success, -1 on error.
int index_save(const Index *index) {
    char temp_path[512];
    snprintf(temp_path, sizeof(temp_path), "%s.tmp", INDEX_FILE);
    
    // Write to temp file
    FILE *fp = fopen(temp_path, "w");
    if (!fp) return -1;
    
    for (int i = 0; i < index->count; i++) {
        const IndexEntry *entry = &index->entries[i];
        char hash_hex[HASH_HEX_SIZE + 1];
        hash_to_hex(&entry->hash, hash_hex);
        
        fprintf(fp, "%o %s %lu %u %s\n",
               entry->mode,
               hash_hex,
               entry->mtime_sec,
               entry->size,
               entry->path);
    }
    
    // Flush to disk
    if (fflush(fp) < 0) {
        fclose(fp);
        unlink(temp_path);
        return -1;
    }
    
    int fd = fileno(fp);
    if (fsync(fd) < 0) {
        fclose(fp);
        unlink(temp_path);
        return -1;
    }
    
    fclose(fp);
    
    // Atomic rename
    if (rename(temp_path, INDEX_FILE) < 0) {
        unlink(temp_path);
        return -1;
    }
    
    return 0;
}

// Stage a file: read its contents, write as a blob, update/add index entry.
// Returns 0 on success, -1 on error.
int index_add(Index *index, const char *path) {
    // Open and read the file
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    
    // Get file size
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    
    if (file_size < 0) {
        fclose(fp);
        return -1;
    }
    
    // Read file data
    void *data = malloc(file_size);
    if (!data) {
        fclose(fp);
        return -1;
    }
    
    if (fread(data, 1, file_size, fp) != (size_t)file_size) {
        fclose(fp);
        free(data);
        return -1;
    }
    
    fclose(fp);
    
    // Write blob to object store
    ObjectID blob_id;
    if (object_write(OBJ_BLOB, data, file_size, &blob_id) < 0) {
        free(data);
        return -1;
    }
    
    free(data);
    
    // Get file stats
    struct stat st;
    if (lstat(path, &st) < 0) return -1;
    
    // Determine file mode
    uint32_t mode = 0100644;  // Regular file
    if (st.st_mode & S_IXUSR) mode = 0100755;  // Executable
    
    // Update or add index entry
    IndexEntry *entry = index_find(index, path);
    if (!entry) {
        // New entry
        if (index->count >= MAX_INDEX_ENTRIES) return -1;
        entry = &index->entries[index->count];
        index->count++;
        strncpy(entry->path, path, sizeof(entry->path) - 1);
        entry->path[sizeof(entry->path) - 1] = '\0';
    }
    
    entry->mode = mode;
    entry->hash = blob_id;
    entry->mtime_sec = st.st_mtime;
    entry->size = st.st_size;
    
    return 0;
}
