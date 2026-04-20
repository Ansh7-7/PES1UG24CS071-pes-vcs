// object.c — Content-addressable object store
//
// Every piece of data (file contents, directory listings, commits) is stored
// as an "object" named by its SHA-256 hash. Objects are stored under
// .pes/objects/XX/YYYYYY... where XX is the first two hex characters of the
// hash (directory sharding).
//
// PROVIDED functions: compute_hash, object_path, object_exists, hash_to_hex, hex_to_hash
// TODO functions:     object_write, object_read

#include "pes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <openssl/evp.h>

// ─── PROVIDED ────────────────────────────────────────────────────────────────

void hash_to_hex(const ObjectID *id, char *hex_out) {
    for (int i = 0; i < HASH_SIZE; i++) {
        sprintf(hex_out + i * 2, "%02x", id->hash[i]);
    }
    hex_out[HASH_HEX_SIZE] = '\0';
}

int hex_to_hash(const char *hex, ObjectID *id_out) {
    if (strlen(hex) < HASH_HEX_SIZE) return -1;
    for (int i = 0; i < HASH_SIZE; i++) {
        unsigned int byte;
        if (sscanf(hex + i * 2, "%2x", &byte) != 1) return -1;
        id_out->hash[i] = (uint8_t)byte;
    }
    return 0;
}

void compute_hash(const void *data, size_t len, ObjectID *id_out) {
    unsigned int hash_len;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
    EVP_DigestUpdate(ctx, data, len);
    EVP_DigestFinal_ex(ctx, id_out->hash, &hash_len);
    EVP_MD_CTX_free(ctx);
}

// Get the filesystem path where an object should be stored.
// Format: .pes/objects/XX/YYYYYYYY...
// The first 2 hex chars form the shard directory; the rest is the filename.
void object_path(const ObjectID *id, char *path_out, size_t path_size) {
    char hex[HASH_HEX_SIZE + 1];
    hash_to_hex(id, hex);
    snprintf(path_out, path_size, "%s/%.2s/%s", OBJECTS_DIR, hex, hex + 2);
}

int object_exists(const ObjectID *id) {
    char path[512];
    object_path(id, path, sizeof(path));
    return access(path, F_OK) == 0;
}

// ─── TODO: Implement these ──────────────────────────────────────────────────

int object_write(ObjectType type, const void *data, size_t len, ObjectID *id_out) {
    const char *type_str;
    
    switch (type) {
        case OBJ_BLOB:   type_str = "blob"; break;
        case OBJ_TREE:   type_str = "tree"; break;
        case OBJ_COMMIT: type_str = "commit"; break;
        default: return -1;
    }
    
    char header[64];
    int header_len = snprintf(header, sizeof(header), "%s %zu", type_str, len);
    if (header_len < 0 || header_len >= (int)sizeof(header)) return -1;
    
    size_t total_len = header_len + 1 + len;
    void *full_object = malloc(total_len);
    if (!full_object) return -1;
    
    memcpy(full_object, header, header_len);
    ((char*)full_object)[header_len] = '\0';
    memcpy((char*)full_object + header_len + 1, data, len);
    
    compute_hash(full_object, total_len, id_out);
    
    if (object_exists(id_out)) {
        free(full_object);
        return 0;
    }
    
    char path[512];
    object_path(id_out, path, sizeof(path));
    
    char shard_dir[512];
    char hex[HASH_HEX_SIZE + 1];
    hash_to_hex(id_out, hex);
    snprintf(shard_dir, sizeof(shard_dir), "%s/%.2s", OBJECTS_DIR, hex);
    
    mkdir(OBJECTS_DIR, 0755);
    mkdir(shard_dir, 0755);
    
    char temp_path[512];
    snprintf(temp_path, sizeof(temp_path), "%s.tmp", path);
    
    int fd = open(temp_path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (fd < 0) {
        free(full_object);
        return -1;
    }
    
    if (write(fd, full_object, total_len) != (ssize_t)total_len) {
        close(fd);
        unlink(temp_path);
        free(full_object);
        return -1;
    }
    
    if (fsync(fd) < 0) {
        close(fd);
        unlink(temp_path);
        free(full_object);
        return -1;
    }
    
    close(fd);
    
    if (rename(temp_path, path) < 0) {
        unlink(temp_path);
        free(full_object);
        return -1;
    }
    
    int dir_fd = open(shard_dir, O_RDONLY);
    if (dir_fd >= 0) {
        fsync(dir_fd);
        close(dir_fd);
    }
    
    free(full_object);
    return 0;
}

int object_read(const ObjectID *id, ObjectType *type_out, void **data_out, size_t *len_out) {
    char path[512];
    object_path(id, path, sizeof(path));
    
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    
    if (file_size < 0) {
        fclose(fp);
        return -1;
    }
    
    char *file_data = malloc(file_size);
    if (!file_data) {
        fclose(fp);
        return -1;
    }
    
    if (fread(file_data, 1, file_size, fp) != (size_t)file_size) {
        fclose(fp);
        free(file_data);
        return -1;
    }
    
    fclose(fp);
    
    ObjectID computed_id;
    compute_hash(file_data, file_size, &computed_id);
    
    if (memcmp(computed_id.hash, id->hash, HASH_SIZE) != 0) {
        free(file_data);
        return -1;
    }
    
    char *null_pos = memchr(file_data, '\0', file_size);
    if (!null_pos) {
        free(file_data);
        return -1;
    }
    
    char type_str[16];
    size_t data_len;
    
    if (sscanf(file_data, "%15s %zu", type_str, &data_len) != 2) {
        free(file_data);
        return -1;
    }
    
    ObjectType type;
    if (strcmp(type_str, "blob") == 0) {
        type = OBJ_BLOB;
    } else if (strcmp(type_str, "tree") == 0) {
        type = OBJ_TREE;
    } else if (strcmp(type_str, "commit") == 0) {
        type = OBJ_COMMIT;
    } else {
        free(file_data);
        return -1;
    }
    
    void *data = malloc(data_len);
    if (!data) {
        free(file_data);
        return -1;
    }
    
    memcpy(data, null_pos + 1, data_len);
    
    *type_out = type;
    *data_out = data;
    *len_out = data_len;
    
    free(file_data);
    return 0;
}
