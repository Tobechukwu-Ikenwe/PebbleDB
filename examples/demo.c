#define _POSIX_C_SOURCE 200809L
#include "pebbledb/file_storage.h"
#include "pebbledb/pebbledb.h"
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEMO_PAGE_SIZE 512u
#define DEMO_PAGE_COUNT 202u
#define READING_SIZE 8u

/* A reading is two little-endian integers: temperature and humidity in
   hundredths of a degree Celsius and percent, respectively. */
static uint8_t page_buffers[DEMO_PAGE_SIZE * 2];

static const char *status_name(pdb_status status) {
    switch (status) {
        case PDB_OK: return "success";
        case PDB_NOT_FOUND: return "record not found";
        case PDB_INVALID: return "invalid argument or database state";
        case PDB_IO: return "storage I/O failure";
        case PDB_CORRUPT: return "database corruption or format mismatch";
        case PDB_FULL: return "database is full";
        case PDB_ORDER: return "key must be greater than the previous key";
        case PDB_BUFFER_TOO_SMALL: return "output buffer is too small";
        case PDB_UNCERTAIN: return "write outcome is uncertain; reopen and check the key";
    }
    return "unknown error";
}

/* 1: valid line, 0: line too long, -1: end of input. */
static int read_line(const char *prompt, char *line, size_t capacity) {
    fputs(prompt,stdout);
    fflush(stdout);
    if (!fgets(line,(int)capacity,stdin)) return -1;
    size_t length=strlen(line);
    if (length && line[length-1]=='\n') {
        line[length-1]='\0';
        return 1;
    }
    if (feof(stdin)) return 1;
    int c;
    while ((c=getchar())!='\n' && c!=EOF) {}
    puts("Input is too long.");
    return 0;
}

static int trailing_space_only(const char *text) {
    while (*text && isspace((unsigned char)*text)) text++;
    return *text=='\0';
}

static int parse_key(const char *text, uint64_t *key) {
    while (isspace((unsigned char)*text)) text++;
    if (!isdigit((unsigned char)*text)) return 0;
    errno=0;
    char *end;
    unsigned long long number=strtoull(text,&end,10);
    if (errno==ERANGE || !trailing_space_only(end) || number>UINT64_MAX) return 0;
    *key=(uint64_t)number;
    return 1;
}

static int parse_hundredths(const char *text, double minimum, double maximum,
                            int32_t *scaled) {
    while (isspace((unsigned char)*text)) text++;
    if (!*text) return 0;
    errno=0;
    char *end;
    double number=strtod(text,&end);
    if (errno==ERANGE || end==text || !trailing_space_only(end) ||
        !(number>=minimum && number<=maximum)) return 0;
    double hundredths=number*100.0;
    *scaled=(int32_t)(hundredths+(hundredths>=0?0.5:-0.5));
    return 1;
}

static void encode_reading(uint8_t data[READING_SIZE], int32_t temperature,
                           uint32_t humidity) {
    uint32_t t=(uint32_t)temperature;
    for (unsigned i=0;i<4;i++) {
        data[i]=(uint8_t)(t>>(8*i));
        data[i+4]=(uint8_t)(humidity>>(8*i));
    }
}

static uint32_t decode_u32(const uint8_t *data) {
    uint32_t value=0;
    for (int i=3;i>=0;i--) value=(value<<8)|data[i];
    return value;
}

static void display_reading(uint64_t key, const uint8_t data[READING_SIZE]) {
    uint32_t encoded_temperature=decode_u32(data);
    uint32_t humidity=decode_u32(data+4);
    int64_t signed_temperature=encoded_temperature<=INT32_MAX?
        (int64_t)encoded_temperature:(int64_t)encoded_temperature-4294967296LL;
    uint64_t magnitude=(uint64_t)(signed_temperature<0?
                                   -signed_temperature:signed_temperature);
    printf("Key %" PRIu64 ": %s%" PRIu64 ".%02" PRIu64
           " C, %" PRIu32 ".%02" PRIu32 "%% humidity\n",
           key,signed_temperature<0?"-":"",magnitude/100,magnitude%100,
           humidity/100,humidity%100);
}

/* Returns -1 when input ends, otherwise 0. */
static int insert_reading(pdb_db *db) {
    char line[128]; uint64_t key; int32_t temperature, humidity;
    int result=read_line("Key (increasing integer): ",line,sizeof(line));
    if (result<0) return -1;
    if (!result || !parse_key(line,&key)) { puts("Enter a valid unsigned integer key."); return 0; }
    result=read_line("Temperature in C (-100 to 150): ",line,sizeof(line));
    if (result<0) return -1;
    if (!result || !parse_hundredths(line,-100.0,150.0,&temperature)) {
        puts("Enter a valid temperature from -100 to 150 C."); return 0;
    }
    result=read_line("Humidity in % (0 to 100): ",line,sizeof(line));
    if (result<0) return -1;
    if (!result || !parse_hundredths(line,0.0,100.0,&humidity)) {
        puts("Enter a valid humidity from 0 to 100%."); return 0;
    }
    uint8_t data[READING_SIZE];
    encode_reading(data,temperature,(uint32_t)humidity);
    pdb_status status=pdb_put(db,key,data,sizeof(data));
    if (status==PDB_OK) {
        fputs("Inserted. ",stdout);
        display_reading(key,data);
    } else printf("Insert failed: %s.\n",status_name(status));
    return 0;
}

static int retrieve_reading(pdb_db *db) {
    char line[128]; uint64_t key;
    int result=read_line("Key to retrieve: ",line,sizeof(line));
    if (result<0) return -1;
    if (!result || !parse_key(line,&key)) { puts("Enter a valid unsigned integer key."); return 0; }
    uint8_t data[READING_SIZE]; uint16_t length=0;
    pdb_status status=pdb_get(db,key,data,sizeof(data),&length);
    if (status==PDB_OK && length==sizeof(data)) display_reading(key,data);
    else if (status==PDB_OK) puts("Record has an unexpected value size.");
    else printf("Retrieve failed: %s.\n",status_name(status));
    return 0;
}

static void display_all(pdb_db *db) {
    pdb_iter iterator;
    pdb_status status=pdb_iter_range(db,0,UINT64_MAX,&iterator);
    if (status!=PDB_OK) { printf("Cannot start scan: %s.\n",status_name(status)); return; }
    uint32_t shown=0;
    for (;;) {
        uint64_t key; uint8_t data[READING_SIZE]; uint16_t length=0;
        status=pdb_iter_next(db,&iterator,&key,data,sizeof(data),&length);
        if (status==PDB_NOT_FOUND) break;
        if (status!=PDB_OK) { printf("Scan failed: %s.\n",status_name(status)); return; }
        if (length!=sizeof(data)) { puts("Record has an unexpected value size."); return; }
        display_reading(key,data);
        shown++;
    }
    if (!shown) puts("No records stored.");
}

static pdb_status open_database(pdb_file *file, pdb_db *db, const char *path,
                                int create) {
    pdb_storage storage;
    pdb_status status=create?
        pdb_file_create_exclusive(file,path,DEMO_PAGE_SIZE,DEMO_PAGE_COUNT,&storage):
        pdb_file_open(file,path,DEMO_PAGE_SIZE,DEMO_PAGE_COUNT,0,&storage);
    if (status!=PDB_OK) return status;
    pdb_config config={storage,page_buffers,sizeof(page_buffers),
                       DEMO_PAGE_SIZE,DEMO_PAGE_COUNT,READING_SIZE};
    status=pdb_open(db,&config,create);
    if (status!=PDB_OK) {
        storage.close(storage.context);
        if (create) unlink(path);
    }
    return status;
}

static void print_menu(void) {
    puts("\n1. Insert a sensor reading");
    puts("2. Retrieve a record by key");
    puts("3. Display all stored records");
    puts("4. Display total record count");
    puts("5. Close and reopen database");
    puts("6. Exit");
}

int main(int argc, char **argv) {
    if (argc!=3 || (strcmp(argv[1],"--create") && strcmp(argv[1],"--open"))) {
        fprintf(stderr,"Usage: %s --create FILE | --open FILE\n",argv[0]);
        return 2;
    }
    const char *path=argv[2];
    int create=!strcmp(argv[1],"--create");
    pdb_file file; pdb_db db;
    pdb_status status=open_database(&file,&db,path,create);
    if (status!=PDB_OK) {
        fprintf(stderr,"Cannot %s '%s': %s.\n",create?"create":"open",path,status_name(status));
        if (create) fputs("--create requires a new path; use --open for an existing database.\n",stderr);
        return 1;
    }
    printf("%s database '%s'. %" PRIu32 " record(s).\n",
           create?"Created new":"Opened existing",path,pdb_count(&db));

    int exit_code=0;
    for (;;) {
        char line[128]; print_menu();
        int result=read_line("Choice: ",line,sizeof(line));
        if (result<0) break;
        if (!result) continue;
        int choice=0;
        if (strlen(line)==1 && line[0]>='1' && line[0]<='6') choice=line[0]-'0';
        if (choice==1) { if (insert_reading(&db)<0) break; }
        else if (choice==2) { if (retrieve_reading(&db)<0) break; }
        else if (choice==3) display_all(&db);
        else if (choice==4) printf("Total records: %" PRIu32 "\n",pdb_count(&db));
        else if (choice==5) {
            status=pdb_close(&db);
            if (status!=PDB_OK) {
                fprintf(stderr,"Close failed: %s.\n",status_name(status));
                exit_code=1; break;
            }
            status=open_database(&file,&db,path,0);
            if (status!=PDB_OK) {
                fprintf(stderr,"Reopen failed: %s.\n",status_name(status));
                return 1;
            }
            printf("Reopened '%s'. %" PRIu32 " record(s).\n",path,pdb_count(&db));
        }
        else if (choice==6) break;
        else puts("Choose a number from 1 to 6.");
    }
    if (db.open && pdb_close(&db)!=PDB_OK) {
        fputs("Failed to close the database cleanly.\n",stderr);
        exit_code=1;
    }
    return exit_code;
}
