# PES-VCS Lab Report

## 1. Introduction

This project implements a simplified Version Control System (VCS) inspired by Git.  
It demonstrates key concepts such as content-addressable storage, tree structures, staging (index), and commit history.

---

## 2. Phase 1: Object Storage

### Objective
To implement content-addressable storage using SHA-256 hashing.

### Implementation
- `object_write()` stores file content as blob objects
- `object_read()` retrieves objects and verifies integrity
- Deduplication ensures identical files are not stored multiple times

### Output

#### Screenshot 1A: Test Output
![Test Objects](screenshots/phase1_test_objects.png)

#### Screenshot 1B: Object Storage Structure
![Objects](screenshots/phase1_objects_structure.png)

---

## 3. Phase 2: Tree Objects

### Objective
To represent directory structure using tree objects.

### Implementation
- Tree objects map filenames to blob hashes
- Built from the staging area (index)

### Output

#### Screenshot 2A: Tree Test Output
![Tree Test](screenshots/phase2_tree_test.png)

#### Screenshot 2B: Raw Tree Object (Hex Dump)
![Tree Object](screenshots/phase2_tree_xxd.png)

---

## 4. Phase 3: Index (Staging Area)

### Objective
To implement a staging area for tracking changes before commit.

### Implementation
- `index_add()` adds files to staging
- `index_load()` reads index
- `index_save()` writes index safely

### Output

#### Screenshot 3A: Status Output
![Status](screenshots/phase3_status.png)

#### Screenshot 3B: Index File
![Index](screenshots/phase3_index.png)

---

## 5. Phase 4: Commits and History

### Objective
To implement commit creation and history traversal.

### Implementation
- `commit_create()` creates snapshots
- `head_read()` reads current branch
- `head_update()` updates branch pointer
- `commit_walk()` traverses history

### Output

#### Screenshot 4A: Commit Log
![Log](screenshots/phase4_log.png)

#### Screenshot 4B: Object Store Growth
![Growth](screenshots/phase4_object_growth.png)

#### Screenshot 4C: HEAD Reference
![HEAD](screenshots/phase4_head.png)

---

## 6. Phase 5: Checkout Analysis

### Process
1. Read target branch reference  
2. Load corresponding commit and tree  
3. Update working directory  
4. Update HEAD and index  

### Challenges
- Handling uncommitted changes  
- Preventing data loss  
- Managing file overwrites safely  

---

## 7. Phase 6: Garbage Collection

### Approach
Mark-and-sweep algorithm:
1. Identify reachable objects  
2. Remove unreachable objects  

### Challenges
- Avoiding race conditions  
- Ensuring safe deletion  
- Maintaining consistency  

---

## 8. Conclusion

- Successfully implemented a working VCS system  
- Covered blobs, trees, index, and commits  
- Demonstrated full workflow from staging to history tracking  
