#ifndef AP_TRACK_COLLECTIONS_H
#define AP_TRACK_COLLECTIONS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

struct CustomTrackLibrary;
struct AP_CollectionRow {
    char title[641], revision[65], pin[65];
    int picked, missing, missingRelic;
};
/* Collections hold only exact file references. Open takes a snapshot, edit
   takes a separate draft, and only Save commits it. */
int AP_CollectionOpen(void);
const char *AP_CollectionError(void);
const char *AP_CollectionName(int index);
int AP_CollectionSize(int index);
int AP_CollectionEdit(int index, const char *name, const struct CustomTrackLibrary *library);
const struct AP_CollectionRow *AP_CollectionTrack(int row);
int AP_CollectionToggle(int row);
int AP_CollectionSave(void);
int AP_CollectionExport(int index, int solo);
#ifdef CTR_EXPANDED_AP
/* Snapshot the verified result of the completed Play Solo Tracks job before
   clearing it. Valid through the next scan or AP_CollectionClose. */
const struct CustomTrackLibrary *AP_CollectionSnapshot(void);
void AP_CollectionClose(void);
const struct AP_CollectionRow *AP_CollectionAvailable(int row);
int AP_CollectionExportOne(int row, int solo);
#endif

/* Portable JSON is one group plus version:1. UTF-8 bytes, no terminator.
   Call Open first. Share returns the byte count (out == NULL queries it)
   or -1 without partial output. Review returns 1..132 rows or -1. The
   borrowed review pointers expire on Cancel, another Review, Open or a
   successful save. Only Accept writes, always as a new group. */
#define AP_COLLECTION_SHARE_MAX (256u * 1024u)
int AP_CollectionShare(int index, char *out, size_t capacity);
int AP_CollectionReview(const char *data, size_t length, const struct CustomTrackLibrary *library);
const char *AP_CollectionReviewName(void);
const struct AP_CollectionRow *AP_CollectionReviewTrack(int row);
const char *AP_CollectionReviewFiles(int row);
int AP_CollectionAccept(void);
void AP_CollectionCancel(void);

/* Explicit Library actions only. Files returns a snapshot count or -1.
   ReviewFile accepts a snapshot index, never caller-provided paths.
   ShareFile exclusively creates one file and returns 1 or -1. */
int AP_CollectionFiles(void);
const char *AP_CollectionFileName(int file);
int AP_CollectionReviewFile(int file, const struct CustomTrackLibrary *library);
int AP_CollectionShareFile(int index, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
