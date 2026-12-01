/* =====================================================================
 *  SMART LIBRARY MANAGEMENT SYSTEM
 *  Syllabus-Based Book Demand Prediction and QR-Enabled
 *  Study-Hall Seat Allocation (Seat-Hoarding Prevention)
 *
 *  Course : C Programming (U25RCSG01)  -  Mini Project
 *  Type   : Menu-driven console application (back end)
 *
 *  Build  : gcc -std=gnu90 -Wall -Wextra smart_library.c -o smart_library
 *  Run    : smart_library            (add --echo to echo typed input)
 * ===================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---------------------------- constants ---------------------------- */
#define NAME_LEN     40
#define TITLE_LEN    60
#define KEY_LEN      80
#define DEPT_LEN     8
#define MAX_SEATS    6
#define MAX_REC      4
#define MAX_LOANS    3
#define MAX_STRIKES  3
#define MAX_KW       40
#define LOG_MAX      40
#define SHORT_LOAN   3
#define NORMAL_LOAN  14
#define FINE_PER_DAY 5
#define ADMIN_PASS   "admin123"

#define F_STUDENTS "students.dat"
#define F_BOOKS    "books.dat"
#define F_LOANS    "loans.dat"
#define F_SEATS    "seats.dat"
#define F_QUEUES   "queues.dat"
#define F_CONFIG   "config.dat"

/* ---------------------------- data types --------------------------- */
typedef struct {
    int  id;
    char name[NAME_LEN];
    char dept[DEPT_LEN];
    int  sem;
    int  strikes;                 /* seat-hoarding violations */
} Student;

typedef struct {
    int  id;
    char title[TITLE_LEN];
    char subject[KEY_LEN];        /* syllabus keywords of the book */
    int  total;
    int  available;
} Book;

typedef struct {
    int loan_id, student_id, book_id;
    int issue_day, due_day, active;
} Loan;

typedef enum { SEAT_FREE, SEAT_OCCUPIED, SEAT_ON_BREAK } SeatState;

typedef struct {
    int       no;
    SeatState state;
    int       student_id;
    char      token[24];          /* simulated QR payload */
    int       since_min;          /* minute when seat was taken */
    int       break_start;        /* minute when break began */
} Seat;

typedef struct {
    char dept[DEPT_LEN];
    int  sem;
    char course[40];
    int  enrolment;
    int  rec[MAX_REC];            /* recommended book ids, 0 = unused */
} Syllabus;

/* one node of a FIFO queue (used for book wait-lists and seat queue) */
typedef struct QNode {
    int sid;                      /* student id                       */
    int ref;                      /* book id, or 0 for the seat queue */
    int joined;                   /* minute at which student joined   */
    struct QNode *next;
} QNode;

typedef struct { QNode *head, *tail; int count; } Queue;

/* activity log: a union keeps either seat details or book details */
typedef union {
    struct { int seat;  int student; } s;
    struct { int book;  int student; } b;
} EventData;

typedef struct {
    int       minute;
    char      kind;               /* 'S' = seat event, 'B' = book event */
    char      text[32];
    EventData d;
} Event;

typedef struct {
    int clock, break_limit, ratio_pct, next_student, next_loan;
} Config;

/* ---------------------------- globals ------------------------------ */
extern int g_clock;               /* storage class: extern (defined below) */
int g_clock = 0;                  /* simulated time in minutes             */
static int g_echo = 0;            /* echo typed input (for screenshots)    */

static int break_limit = 15;      /* minutes allowed away from the seat    */
static int ratio_pct   = 10;      /* copies needed per 100 enrolled        */
static int next_student = 1001;
static int next_loan    = 1;

static Student *students = NULL;  static int n_students = 0, cap_students = 0;
static Book    *books    = NULL;  static int n_books    = 0, cap_books    = 0;
static Loan    *loans    = NULL;  static int n_loans    = 0, cap_loans    = 0;
static Seat     seats[MAX_SEATS];
static Queue    waitq = { NULL, NULL, 0 };   /* book wait-lists  */
static Queue    seatq = { NULL, NULL, 0 };   /* seat queue       */
static Event    ev_log[LOG_MAX];
static int      ev_count = 0;
static int      cur_course = -1;             /* index into SYLLABUS */

static const char *DEPTS[] = { "CSE", "ECE", "MECH" };
#define N_DEPT 3

static const Syllabus SYLLABUS[] = {
    { "CSE",  1, "Programming in C",             120, {101, 112,   0, 0} },
    { "CSE",  3, "Data Structures",              110, {102, 101, 103, 0} },
    { "CSE",  4, "Operating Systems",            105, {104, 102,   0, 0} },
    { "CSE",  5, "Database Management Systems",  100, {105, 103,   0, 0} },
    { "CSE",  6, "Computer Networks",             95, {106, 104,   0, 0} },
    { "ECE",  3, "Digital Electronics",           90, {107, 112,   0, 0} },
    { "ECE",  4, "Signals and Systems",           85, {108, 112,   0, 0} },
    { "ECE",  5, "Microprocessors",               80, {109, 107,   0, 0} },
    { "MECH", 3, "Thermodynamics",                70, {110, 112,   0, 0} },
    { "MECH", 4, "Fluid Mechanics",               65, {111, 112,   0, 0} }
};
#define N_SYL ((int)(sizeof(SYLLABUS) / sizeof(SYLLABUS[0])))

static void save_all(void);

/* =================================================================== */
/*  1. INPUT HELPERS (validation and error handling)                   */
/* =================================================================== */
static void read_line(char *buf, size_t n)
{
    if (fgets(buf, (int)n, stdin) == NULL) {
        save_all();
        printf("\n[Input closed] Data saved. Exiting.\n");
        exit(0);
    }
    buf[strcspn(buf, "\r\n")] = '\0';
    if (g_echo) printf("%s\n", buf);
}

static int read_int(const char *prompt, int lo, int hi)
{
    char buf[32], *end;
    long v;
    for (;;) {
        printf("%s", prompt);
        read_line(buf, sizeof buf);
        v = strtol(buf, &end, 10);
        if (end != buf && *end == '\0' && v >= lo && v <= hi)
            return (int)v;
        printf("  ! Invalid input. Enter a number from %d to %d.\n", lo, hi);
    }
}

static void read_text(const char *prompt, char *out, size_t n)
{
    for (;;) {
        printf("%s", prompt);
        read_line(out, n);
        if (out[0] != '\0') return;
        printf("  ! This field cannot be empty.\n");
    }
}

/* case-insensitive substring test using pointer arithmetic */
static int str_icontains(const char *hay, const char *needle)
{
    const char *h, *a, *b;
    if (*needle == '\0') return 0;
    for (h = hay; *h; h++) {
        a = h; b = needle;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            a++; b++;
        }
        if (*b == '\0') return 1;
    }
    return 0;
}

/* common words ignored while extracting keywords from a syllabus */
static int is_stopword(const char *w)
{
    static const char *STOP[] = { "and", "the", "for", "with", "unit", "from",
                                  "into", "their", "using", "its", "are", "type" };
    size_t i;
    for (i = 0; i < sizeof(STOP) / sizeof(STOP[0]); i++)
        if (str_icontains(w, STOP[i]) && strlen(w) == strlen(STOP[i])) return 1;
    return 0;
}

static void banner(const char *title)
{
    printf("\n=============================================\n");
    printf("  %s\n", title);
    printf("=============================================\n");
}

static void show_time(void)
{
    printf("Simulated time : Day %d, %02d:%02d   (break limit %d min)\n",
           g_clock / 1440 + 1, (g_clock % 1440) / 60, g_clock % 60, break_limit);
}

/* =================================================================== */
/*  2. DYNAMIC MEMORY, QUEUES AND ACTIVITY LOG                         */
/* =================================================================== */
static void *grow(void *p, int *cap, size_t sz, int need)
{
    int nc;
    void *q;
    if (need <= *cap) return p;
    nc = (*cap > 0) ? *cap * 2 : 16;
    while (nc < need) nc *= 2;
    q = realloc(p, (size_t)nc * sz);
    if (q == NULL) {
        fprintf(stderr, "Fatal: out of memory.\n");
        exit(1);
    }
    *cap = nc;
    return q;
}

static void q_push(Queue *q, int sid, int ref)
{
    QNode *n = (QNode *)malloc(sizeof(QNode));
    if (n == NULL) { fprintf(stderr, "Fatal: out of memory.\n"); exit(1); }
    n->sid = sid; n->ref = ref; n->joined = g_clock; n->next = NULL;
    if (q->tail) q->tail->next = n; else q->head = n;
    q->tail = n;
    q->count++;
}

/* remove the first node with matching ref that satisfies ok() */
static int q_pop_first(Queue *q, int ref, int (*ok)(int, int), int *sid_out)
{
    QNode *prev = NULL, *n;
    for (n = q->head; n != NULL; prev = n, n = n->next) {
        if (n->ref != ref) continue;
        if (ok != NULL && !ok(n->sid, ref)) continue;
        *sid_out = n->sid;
        if (prev) prev->next = n->next; else q->head = n->next;
        if (q->tail == n) q->tail = prev;
        free(n);
        q->count--;
        return 1;
    }
    return 0;
}

static int q_position(const Queue *q, int sid, int ref)
{
    const QNode *n;
    int pos = 0;
    for (n = q->head; n != NULL; n = n->next)
        if (n->ref == ref) {
            pos++;
            if (n->sid == sid) return pos;
        }
    return 0;
}

static int q_count_ref(const Queue *q, int ref)
{
    const QNode *n;
    int c = 0;
    for (n = q->head; n != NULL; n = n->next) if (n->ref == ref) c++;
    return c;
}

static void q_free(Queue *q)
{
    QNode *n;
    while (q->head) { n = q->head; q->head = n->next; free(n); }
    q->tail = NULL; q->count = 0;
}

static void log_seat(int seat, int sid, const char *txt)
{
    Event *e = &ev_log[ev_count % LOG_MAX];
    e->minute = g_clock; e->kind = 'S';
    strncpy(e->text, txt, sizeof e->text - 1); e->text[sizeof e->text - 1] = '\0';
    e->d.s.seat = seat; e->d.s.student = sid;
    ev_count++;
}

static void log_book(int book, int sid, const char *txt)
{
    Event *e = &ev_log[ev_count % LOG_MAX];
    e->minute = g_clock; e->kind = 'B';
    strncpy(e->text, txt, sizeof e->text - 1); e->text[sizeof e->text - 1] = '\0';
    e->d.b.book = book; e->d.b.student = sid;
    ev_count++;
}

/* =================================================================== */
/*  3. FILE HANDLING                                                   */
/* =================================================================== */
static void write_blob(const char *file, const void *data, int n, size_t sz)
{
    FILE *fp = fopen(file, "wb");
    if (fp == NULL) { printf("  ! Warning: cannot write %s\n", file); return; }
    fwrite(&n, sizeof n, 1, fp);
    if (n > 0) fwrite(data, sz, (size_t)n, fp);
    fclose(fp);
}

static void *read_blob(const char *file, int *n, int *cap, size_t sz)
{
    FILE *fp = fopen(file, "rb");
    void *p = NULL;
    *n = 0; *cap = 0;
    if (fp == NULL) return NULL;
    if (fread(n, sizeof *n, 1, fp) != 1 || *n < 0) { *n = 0; fclose(fp); return NULL; }
    if (*n > 0) {
        p = grow(NULL, cap, sz, *n);
        if (fread(p, sz, (size_t)*n, fp) != (size_t)*n) *n = 0;
    }
    fclose(fp);
    return p;
}

static void save_queue(FILE *fp, const Queue *q)
{
    const QNode *n;
    int row[3];
    fwrite(&q->count, sizeof(int), 1, fp);
    for (n = q->head; n != NULL; n = n->next) {
        row[0] = n->sid; row[1] = n->ref; row[2] = n->joined;
        fwrite(row, sizeof row, 1, fp);
    }
}

static void load_queue(FILE *fp, Queue *q)
{
    int cnt = 0, i, row[3];
    if (fread(&cnt, sizeof cnt, 1, fp) != 1) return;
    for (i = 0; i < cnt; i++) {
        if (fread(row, sizeof row, 1, fp) != 1) return;
        q_push(q, row[0], row[1]);
        q->tail->joined = row[2];
    }
}

static void save_all(void)
{
    FILE *fp;
    Config c;
    write_blob(F_STUDENTS, students, n_students, sizeof(Student));
    write_blob(F_BOOKS, books, n_books, sizeof(Book));
    write_blob(F_LOANS, loans, n_loans, sizeof(Loan));
    fp = fopen(F_SEATS, "wb");
    if (fp) { fwrite(seats, sizeof(Seat), MAX_SEATS, fp); fclose(fp); }
    fp = fopen(F_QUEUES, "wb");
    if (fp) { save_queue(fp, &waitq); save_queue(fp, &seatq); fclose(fp); }
    c.clock = g_clock; c.break_limit = break_limit; c.ratio_pct = ratio_pct;
    c.next_student = next_student; c.next_loan = next_loan;
    fp = fopen(F_CONFIG, "wb");
    if (fp) { fwrite(&c, sizeof c, 1, fp); fclose(fp); }
}

static void add_book_record(int id, const char *title, const char *subject, int total)
{
    Book *b;
    books = (Book *)grow(books, &cap_books, sizeof(Book), n_books + 1);
    b = &books[n_books++];
    b->id = id;
    strncpy(b->title, title, TITLE_LEN - 1);   b->title[TITLE_LEN - 1] = '\0';
    strncpy(b->subject, subject, KEY_LEN - 1); b->subject[KEY_LEN - 1] = '\0';
    b->total = total; b->available = total;
}

static void seed_books(void)
{
    add_book_record(101, "Programming in ANSI C", "c programming pointers arrays structures files functions", 4);
    add_book_record(102, "Data Structures Using C", "data structures stack queue linked list tree sorting", 3);
    add_book_record(103, "Introduction to Algorithms", "algorithms sorting graph searching dynamic programming", 3);
    add_book_record(104, "Operating System Concepts", "operating system process scheduling memory deadlock files", 3);
    add_book_record(105, "Database System Concepts", "database sql normalization transactions relational", 10);
    add_book_record(106, "Computer Networks", "networks tcp ip routing osi protocols", 2);
    add_book_record(107, "Digital Design", "digital logic gates flip flops counters combinational", 3);
    add_book_record(108, "Signals and Systems", "signals systems fourier laplace transform convolution", 9);
    add_book_record(109, "Microprocessor Interfacing", "microprocessor 8086 assembly interfacing memory", 8);
    add_book_record(110, "Engineering Thermodynamics", "thermodynamics heat entropy cycles energy", 7);
    add_book_record(111, "Fluid Mechanics", "fluid flow pressure bernoulli viscosity", 7);
    add_book_record(112, "Engineering Mathematics", "calculus matrices differential equations vectors", 5);
}

static void load_all(void)
{
    FILE *fp;
    Config c;
    int i;

    students = (Student *)read_blob(F_STUDENTS, &n_students, &cap_students, sizeof(Student));
    books    = (Book *)read_blob(F_BOOKS, &n_books, &cap_books, sizeof(Book));
    loans    = (Loan *)read_blob(F_LOANS, &n_loans, &cap_loans, sizeof(Loan));
    if (n_books == 0) seed_books();

    for (i = 0; i < MAX_SEATS; i++) {
        memset(&seats[i], 0, sizeof(Seat));
        seats[i].no = i + 1;
        seats[i].state = SEAT_FREE;
    }
    fp = fopen(F_SEATS, "rb");
    if (fp) { if (fread(seats, sizeof(Seat), MAX_SEATS, fp) != MAX_SEATS) { /* keep defaults */ } fclose(fp); }
    fp = fopen(F_QUEUES, "rb");
    if (fp) { load_queue(fp, &waitq); load_queue(fp, &seatq); fclose(fp); }
    fp = fopen(F_CONFIG, "rb");
    if (fp) {
        if (fread(&c, sizeof c, 1, fp) == 1) {
            g_clock = c.clock; break_limit = c.break_limit; ratio_pct = c.ratio_pct;
            next_student = c.next_student; next_loan = c.next_loan;
        }
        fclose(fp);
    }
}

/* =================================================================== */
/*  4. LOOKUP HELPERS                                                  */
/* =================================================================== */
static Student *find_student(int id)
{
    Student *p;
    for (p = students; p < students + n_students; p++) if (p->id == id) return p;
    return NULL;
}

static Book *find_book(int id)
{
    Book *p;
    for (p = books; p < books + n_books; p++) if (p->id == id) return p;
    return NULL;
}

static int active_loans(int sid)
{
    int i, c = 0;
    for (i = 0; i < n_loans; i++) if (loans[i].active && loans[i].student_id == sid) c++;
    return c;
}

static Loan *find_loan(int sid, int bid)
{
    int i;
    for (i = 0; i < n_loans; i++)
        if (loans[i].active && loans[i].student_id == sid && loans[i].book_id == bid)
            return &loans[i];
    return NULL;
}

static int seat_of_student(int sid)
{
    int i;
    for (i = 0; i < MAX_SEATS; i++)
        if (seats[i].state != SEAT_FREE && seats[i].student_id == sid) return i;
    return -1;
}

/* =================================================================== */
/*  5. MODULE 1 : SYLLABUS-MAPPED DEMAND PREDICTION                    */
/* =================================================================== */
static int current_day(void) { return g_clock / 1440 + 1; }

static int copies_needed(int enrolment)
{
    return (enrolment * ratio_pct + 99) / 100;      /* round up */
}

/* demand is the sum over every course that recommends the book */
static int book_demand(int bid)
{
    const Syllabus *s;
    int k, total = 0;
    for (s = SYLLABUS; s < SYLLABUS + N_SYL; s++)
        for (k = 0; k < MAX_REC; k++)
            if (s->rec[k] == bid) total += copies_needed(s->enrolment);
    return total;
}

static int book_shortage(const Book *b)
{
    int d = book_demand(b->id) - b->total;
    return d > 0 ? d : 0;
}

/* strict short-loan rotation for books that are in shortage */
static int loan_days_for(const Book *b)
{
    return book_shortage(b) > 0 ? SHORT_LOAN : NORMAL_LOAN;
}

static int eligible_book(int sid, int bid)
{
    const Student *st = find_student(sid);
    return st != NULL && active_loans(sid) < MAX_LOANS && find_loan(sid, bid) == NULL;
}

static void issue_book(Student *st, Book *b)
{
    Loan *l;
    loans = (Loan *)grow(loans, &cap_loans, sizeof(Loan), n_loans + 1);
    l = &loans[n_loans++];
    l->loan_id = next_loan++;
    l->student_id = st->id; l->book_id = b->id;
    l->issue_day = current_day();
    l->due_day = l->issue_day + loan_days_for(b);
    l->active = 1;
    b->available--;
    log_book(b->id, st->id, "book issued");
}

/* hand a returned copy to the first eligible student on the wait-list */
static void allocate_waitlist(Book *b)
{
    int sid;
    Student *st;
    if (b->available <= 0) return;
    if (q_pop_first(&waitq, b->id, eligible_book, &sid)) {
        st = find_student(sid);
        issue_book(st, b);
        printf("  >> Wait-list: '%s' auto-issued to %s (ID %d), due Day %d.\n",
               b->title, st->name, st->id, find_loan(sid, b->id)->due_day);
    }
}

static void do_issue(Student *st)
{
    Book *b;
    int id, pos;
    id = read_int("Enter Book ID to borrow : ", 1, 99999);
    b = find_book(id);
    if (b == NULL) { printf("  ! No book with ID %d.\n", id); return; }
    if (find_loan(st->id, id)) { printf("  ! You already hold this book.\n"); return; }
    if (active_loans(st->id) >= MAX_LOANS) {
        printf("  ! Loan limit (%d books) reached. Return a book first.\n", MAX_LOANS);
        return;
    }
    if (b->available > 0) {
        issue_book(st, b);
        printf("  OK: '%s' issued for %d days (due Day %d).\n", b->title,
               loan_days_for(b), find_loan(st->id, id)->due_day);
    } else {
        pos = q_position(&waitq, st->id, id);
        if (pos == 0) {
            q_push(&waitq, st->id, id);
            pos = q_position(&waitq, st->id, id);
            log_book(id, st->id, "joined wait-list");
            printf("  No copy free. You joined the wait-list at position %d.\n", pos);
        } else {
            printf("  You are already on the wait-list at position %d.\n", pos);
        }
    }
}

static void do_return(Student *st)
{
    Loan *l;
    Book *b;
    int id, late, fine;
    id = read_int("Enter Book ID to return : ", 1, 99999);
    l = find_loan(st->id, id);
    if (l == NULL) { printf("  ! You have not borrowed book %d.\n", id); return; }
    b = find_book(id);
    l->active = 0;
    b->available++;
    log_book(id, st->id, "book returned");
    late = current_day() - l->due_day;
    fine = late > 0 ? late * FINE_PER_DAY : 0;
    printf("  OK: '%s' returned.", b->title);
    if (fine > 0) printf(" Overdue %d day(s). Fine = Rs %d.", late, fine);
    printf("\n");
    allocate_waitlist(b);
}

static void print_book_header(void)
{
    printf("%-5s %-30s %5s %5s %6s %8s %5s  %s\n",
           "ID", "Title", "Total", "Avail", "Demand", "Shortage", "Wait", "Status");
    printf("------------------------------------------------------------------------------\n");
}

static void print_book_row(const Book *b)
{
    int dem = book_demand(b->id), sh = book_shortage(b);
    printf("%-5d %-30.30s %5d %5d %6d %8d %5d  %s\n", b->id, b->title, b->total,
           b->available, dem, sh, q_count_ref(&waitq, b->id),
           sh > 0 ? "SHORTAGE" : "Adequate");
}

static void select_course(Student *st)
{
    int d, i, sem, n = 0, pick, idx[N_SYL];
    printf("\nDepartments:\n");
    for (d = 0; d < N_DEPT; d++) printf("  %d. %s\n", d + 1, DEPTS[d]);
    d = read_int("Choose department : ", 1, N_DEPT) - 1;
    sem = read_int("Semester (1-8)    : ", 1, 8);
    printf("\nCourses available for %s, semester %d:\n", DEPTS[d], sem);
    for (i = 0; i < N_SYL; i++)
        if (strcmp(SYLLABUS[i].dept, DEPTS[d]) == 0 && SYLLABUS[i].sem == sem) {
            idx[n++] = i;
            printf("  %d. %s (enrolment %d)\n", n, SYLLABUS[i].course, SYLLABUS[i].enrolment);
        }
    if (n == 0) { printf("  ! No syllabus is registered for this department/semester.\n"); return; }
    pick = read_int("Choose course : ", 1, n) - 1;
    cur_course = idx[pick];
    strcpy(st->dept, DEPTS[d]);
    st->sem = sem;
    printf("  Course selected: %s\n", SYLLABUS[cur_course].course);
}

static void show_recommendations(void)
{
    const Syllabus *s;
    const Book *b;
    int k, need;
    if (cur_course < 0) { printf("  ! Select your course first (option 1).\n"); return; }
    s = &SYLLABUS[cur_course];
    banner("SYLLABUS-BASED BOOK RECOMMENDATIONS");
    printf("Course     : %s (%s, Sem %d)\nEnrolment  : %d students\n", s->course, s->dept, s->sem, s->enrolment);
    printf("Copies needed per recommended book at %d%% ratio: %d\n\n", ratio_pct, copies_needed(s->enrolment));
    print_book_header();
    for (k = 0; k < MAX_REC; k++) {
        if (s->rec[k] == 0) continue;
        b = find_book(s->rec[k]);
        if (b) print_book_row(b);
    }
    need = 0;
    for (k = 0; k < MAX_REC; k++) {
        b = (s->rec[k] != 0) ? find_book(s->rec[k]) : NULL;
        if (b && book_shortage(b) > 0) need++;
    }
    printf("\n%d of the recommended books are in SHORTAGE; their loan period is %d days.\n",
           need, SHORT_LOAN);
}

static void keyword_search(void)
{
    char fname[80], *text, *p, *start, *kw[MAX_KW];
    FILE *fp;
    size_t n;
    int nkw = 0, i, j, k, tmp, score[256], order[256], cnt = 0;
    Book *b;

    printf("Syllabus text file (press Enter to type keywords instead): ");
    read_line(fname, sizeof fname);
    text = (char *)malloc(4096);
    if (text == NULL) { printf("  ! Out of memory.\n"); return; }
    if (fname[0] != '\0') {
        fp = fopen(fname, "r");
        if (fp == NULL) { printf("  ! Cannot open file '%s'.\n", fname); free(text); return; }
        n = fread(text, 1, 4095, fp);
        text[n] = '\0';
        fclose(fp);
        printf("  Read %lu characters from %s.\n", (unsigned long)n, fname);
    } else {
        printf("Enter syllabus topics : ");
        read_line(text, 512);
    }
    p = text;
    while (*p && nkw < MAX_KW) {
        while (*p && !isalnum((unsigned char)*p)) p++;
        if (*p == '\0') break;
        start = p;
        while (isalnum((unsigned char)*p)) p++;
        if (*p) { *p = '\0'; p++; }
        if (strlen(start) >= 3 && !is_stopword(start)) kw[nkw++] = start;
    }
    if (nkw == 0) { printf("  ! No usable keywords found.\n"); free(text); return; }
    printf("  %d keyword(s) extracted from the syllabus.\n\n", nkw);

    for (b = books, i = 0; b < books + n_books && i < 256; b++, i++) {
        score[i] = 0;
        for (k = 0; k < nkw; k++)
            if (str_icontains(b->subject, kw[k]) || str_icontains(b->title, kw[k])) score[i]++;
        if (score[i] > 0) order[cnt++] = i;
    }
    for (i = 0; i < cnt - 1; i++)                 /* selection sort, best first */
        for (j = i + 1; j < cnt; j++)
            if (score[order[j]] > score[order[i]]) { tmp = order[i]; order[i] = order[j]; order[j] = tmp; }
    if (cnt == 0) { printf("  No library book matches this syllabus.\n"); free(text); return; }
    printf("%-5s %-32s %7s %5s\n", "ID", "Title", "Matches", "Avail");
    printf("------------------------------------------------------\n");
    for (i = 0; i < cnt && i < 6; i++) {
        b = &books[order[i]];
        printf("%-5d %-32.32s %7d %5d\n", b->id, b->title, score[order[i]], b->available);
    }
    free(text);
}

static void my_status(const Student *st)
{
    int i, pos, any = 0, s;
    banner("MY LOANS, WAIT-LISTS AND SEAT");
    printf("Student : %s (ID %d)   Dept %s  Sem %d   Seat strikes %d/%d\n", st->name, st->id,
           st->dept, st->sem, st->strikes, MAX_STRIKES);
    printf("\nActive loans:\n");
    for (i = 0; i < n_loans; i++)
        if (loans[i].active && loans[i].student_id == st->id) {
            printf("  Book %d  %-28.28s  due Day %d\n", loans[i].book_id,
                   find_book(loans[i].book_id)->title, loans[i].due_day);
            any = 1;
        }
    if (!any) printf("  (none)\n");
    printf("Wait-lists:\n");
    any = 0;
    for (i = 0; i < n_books; i++) {
        pos = q_position(&waitq, st->id, books[i].id);
        if (pos) { printf("  Book %d  %-28.28s  position %d\n", books[i].id, books[i].title, pos); any = 1; }
    }
    if (!any) printf("  (none)\n");
    s = seat_of_student(st->id);
    if (s >= 0) printf("Seat    : %d (%s)\n", seats[s].no, seats[s].state == SEAT_ON_BREAK ? "on break" : "occupied");
    else if (q_position(&seatq, st->id, 0)) printf("Seat    : waiting in queue, position %d\n", q_position(&seatq, st->id, 0));
    else printf("Seat    : none\n");
}

/* =================================================================== */
/*  6. MODULE 2 : STUDY-HALL SEAT ALLOCATION AND QR CHECK-IN           */
/* =================================================================== */
/* recursive checksum of a string (protects the simulated QR payload) */
static int checksum(const char *s)
{
    if (*s == '\0') return 0;
    return ((unsigned char)*s + checksum(s + 1)) % 997;
}

static void make_token(Seat *s)
{
    char base[20];
    sprintf(base, "LIB-S%02d-R%d", s->no, s->student_id);
    sprintf(s->token, "%s-%03d", base, checksum(base));
}

static Seat *verify_token(const char *tok)
{
    char copy[40], *dash;
    int i;
    if (strlen(tok) >= sizeof copy) return NULL;
    strcpy(copy, tok);
    dash = strrchr(copy, '-');
    if (dash == NULL) return NULL;
    *dash = '\0';
    if (checksum(copy) != atoi(dash + 1)) return NULL;
    for (i = 0; i < MAX_SEATS; i++)
        if (seats[i].state != SEAT_FREE && strcmp(seats[i].token, tok) == 0) return &seats[i];
    return NULL;
}

static int eligible_seat(int sid, int unused)
{
    const Student *st = find_student(sid);
    (void)unused;
    return st != NULL && st->strikes < MAX_STRIKES && seat_of_student(sid) < 0;
}

static void assign_seat(Seat *s, int sid)
{
    s->state = SEAT_OCCUPIED;
    s->student_id = sid;
    s->since_min = g_clock;
    s->break_start = 0;
    make_token(s);
    log_seat(s->no, sid, "seat assigned");
}

static void allocate_seat_from_queue(Seat *s)
{
    int sid;
    if (q_pop_first(&seatq, 0, eligible_seat, &sid)) {
        assign_seat(s, sid);
        printf("  >> Queue: Seat %d allocated to %s (ID %d). QR token: %s\n", s->no,
               find_student(sid)->name, sid, s->token);
    }
}

static void free_seat(Seat *s)
{
    s->state = SEAT_FREE; s->student_id = 0; s->token[0] = '\0';
    s->since_min = 0; s->break_start = 0;
}

/* called before every menu: releases seats whose break limit was exceeded */
static void process_expiry(void)
{
    int i, sid;
    Student *st;
    static int total_released = 0;               /* storage class: static */
    for (i = 0; i < MAX_SEATS; i++) {
        if (seats[i].state == SEAT_ON_BREAK && g_clock - seats[i].break_start > break_limit) {
            sid = seats[i].student_id;
            st = find_student(sid);
            if (st) st->strikes++;
            total_released++;
            printf("  [!] Seat %d released: student %d exceeded the %d-minute break limit"
                   " (strike %d). Total auto-releases: %d\n", seats[i].no, sid, break_limit,
                   st ? st->strikes : 0, total_released);
            log_seat(seats[i].no, sid, "released: break expired");
            free_seat(&seats[i]);
            allocate_seat_from_queue(&seats[i]);
        }
    }
}

static void show_seats(void)
{
    int i, left;
    banner("STUDY-HALL SEAT STATUS");
    show_time();
    printf("%-5s %-10s %-9s %-20s %s\n", "Seat", "State", "Student", "QR token", "Note");
    printf("------------------------------------------------------------------\n");
    for (i = 0; i < MAX_SEATS; i++) {
        if (seats[i].state == SEAT_FREE) {
            printf("%-5d %-10s %-9s %-20s\n", seats[i].no, "FREE", "-", "-");
        } else if (seats[i].state == SEAT_OCCUPIED) {
            printf("%-5d %-10s %-9d %-20s since min %d\n", seats[i].no, "OCCUPIED",
                   seats[i].student_id, seats[i].token, seats[i].since_min);
        } else {
            left = break_limit - (g_clock - seats[i].break_start);
            printf("%-5d %-10s %-9d %-20s %d min left to return\n", seats[i].no, "ON BREAK",
                   seats[i].student_id, seats[i].token, left);
        }
    }
    printf("Students waiting in seat queue: %d\n", seatq.count);
}

static void request_seat(Student *st)
{
    int i;
    if (st->strikes >= MAX_STRIKES) {
        printf("  ! Seat booking blocked: %d hoarding strikes recorded. See the librarian.\n", st->strikes);
        return;
    }
    if (seat_of_student(st->id) >= 0) { printf("  ! You already hold a seat.\n"); return; }
    if (q_position(&seatq, st->id, 0)) {
        printf("  ! You are already queued at position %d.\n", q_position(&seatq, st->id, 0));
        return;
    }
    for (i = 0; i < MAX_SEATS; i++)
        if (seats[i].state == SEAT_FREE) {
            assign_seat(&seats[i], st->id);
            printf("  OK: Seat %d is yours. QR token (print/scan at desk): %s\n", seats[i].no, seats[i].token);
            return;
        }
    q_push(&seatq, st->id, 0);
    log_seat(0, st->id, "joined seat queue");
    printf("  Hall is full. You joined the seat queue at position %d.\n", q_position(&seatq, st->id, 0));
}

static void qr_scan(Student *st)
{
    char tok[40];
    Seat *s;
    int away;
    printf("Enter the QR token printed on your seat : ");
    read_line(tok, sizeof tok);
    s = verify_token(tok);
    if (s == NULL) { printf("  ! Invalid, tampered or expired QR token.\n"); return; }
    if (s->student_id != st->id) { printf("  ! This token belongs to another student.\n"); return; }
    if (s->state == SEAT_OCCUPIED) {
        s->state = SEAT_ON_BREAK;
        s->break_start = g_clock;
        log_seat(s->no, st->id, "break started");
        printf("  Break started on seat %d. Scan again within %d minutes or the seat is released.\n",
               s->no, break_limit);
    } else {
        away = g_clock - s->break_start;
        s->state = SEAT_OCCUPIED;
        log_seat(s->no, st->id, "returned from break");
        printf("  Welcome back! Seat %d restored after %d minute(s) away.\n", s->no, away);
    }
}

static void checkout_seat(Student *st)
{
    int i = seat_of_student(st->id);
    if (i < 0) {
        printf("  ! You do not hold a seat.\n");
        return;
    }
    log_seat(seats[i].no, st->id, "seat checked out");
    printf("  Seat %d checked out after %d minutes. Thank you!\n", seats[i].no, g_clock - seats[i].since_min);
    free_seat(&seats[i]);
    allocate_seat_from_queue(&seats[i]);
}

/* =================================================================== */
/*  7. REGISTRATION AND MENUS                                          */
/* =================================================================== */
static void register_student(void)
{
    Student *st;
    int d, i, ok;
    char name[NAME_LEN];
    banner("STUDENT REGISTRATION");
    for (;;) {
        read_text("Full name            : ", name, sizeof name);
        ok = 1;
        for (i = 0; name[i]; i++)
            if (!isalpha((unsigned char)name[i]) && name[i] != ' ' && name[i] != '.') ok = 0;
        if (ok) break;
        printf("  ! Name may contain only letters, spaces and dots.\n");
    }
    for (d = 0; d < N_DEPT; d++) printf("  %d. %s\n", d + 1, DEPTS[d]);
    d = read_int("Department number    : ", 1, N_DEPT) - 1;
    students = (Student *)grow(students, &cap_students, sizeof(Student), n_students + 1);
    st = &students[n_students++];
    st->id = next_student++;
    strcpy(st->name, name);
    strcpy(st->dept, DEPTS[d]);
    st->sem = read_int("Semester (1-8)       : ", 1, 8);
    st->strikes = 0;
    printf("  Registered! Your Student ID is %d (keep it for login).\n", st->id);
}

static void student_menu(Student *st)
{
    int ch;
    cur_course = -1;
    do {
        process_expiry();
        banner("STUDENT MENU");
        printf("Logged in: %s (ID %d, %s Sem %d)\n", st->name, st->id, st->dept, st->sem);
        show_time();
        printf(" 1. Select Department / Course / Semester\n");
        printf(" 2. Syllabus-Based Book Recommendations\n");
        printf(" 3. Match Syllabus Topics to Library Books\n");
        printf(" 4. Borrow Book / Join Wait-List\n");
        printf(" 5. Return Book\n");
        printf(" 6. My Loans, Wait-Lists and Seat\n");
        printf(" 7. View Study-Hall Seat Availability\n");
        printf(" 8. Request Seat (Check-In)\n");
        printf(" 9. Scan QR (Start / End Break)\n");
        printf("10. Check-Out From Seat\n");
        printf("11. Logout\n");
        ch = read_int("Enter your choice : ", 1, 11);
        switch (ch) {
            case 1:  select_course(st); break;
            case 2:  show_recommendations(); break;
            case 3:  keyword_search(); break;
            case 4:  do_issue(st); break;
            case 5:  do_return(st); break;
            case 6:  my_status(st); break;
            case 7:  show_seats(); break;
            case 8:  request_seat(st); break;
            case 9:  qr_scan(st); break;
            case 10: checkout_seat(st); break;
            default: break;
        }
        save_all();
    } while (ch != 11);
}

static void add_book(void)
{
    char title[TITLE_LEN], subj[KEY_LEN];
    int id, copies;
    id = read_int("New Book ID (100-9999) : ", 100, 9999);
    if (find_book(id)) { printf("  ! Book ID already exists.\n"); return; }
    read_text("Title                 : ", title, sizeof title);
    read_text("Syllabus keywords      : ", subj, sizeof subj);
    copies = read_int("Number of copies      : ", 1, 500);
    add_book_record(id, title, subj, copies);
    printf("  Book %d added.\n", id);
}

static void show_books(void)
{
    const Book *b;
    banner("LIBRARY CATALOGUE AND DEMAND STATUS");
    print_book_header();
    for (b = books; b < books + n_books; b++) print_book_row(b);
}

static void update_copies(void)
{
    Book *b;
    int id, delta, borrowed;
    id = read_int("Book ID : ", 1, 99999);
    b = find_book(id);
    if (!b) { printf("  ! Book not found.\n"); return; }
    borrowed = b->total - b->available;
    printf("  '%s': total %d, borrowed %d\n", b->title, b->total, borrowed);
    delta = read_int("New total copies : ", borrowed, 500);
    b->available += delta - b->total;
    b->total = delta;
    printf("  Updated. Total %d, available %d.\n", b->total, b->available);
    while (b->available > 0 && q_count_ref(&waitq, b->id) > 0) {
        int before = b->available;
        allocate_waitlist(b);
        if (b->available == before) break;
    }
}

static void delete_book(void)
{
    int id, i;
    char ans[8];
    id = read_int("Book ID to delete : ", 1, 99999);
    if (find_book(id) == NULL) { printf("  ! Book not found.\n"); return; }
    i = (int)(find_book(id) - books);
    if (books[i].available != books[i].total) { printf("  ! Copies are on loan; cannot delete.\n"); return; }
    printf("  Delete '%s'? (y/n) : ", books[i].title);
    read_line(ans, sizeof ans);
    if (tolower((unsigned char)ans[0]) != 'y') { printf("  Cancelled.\n"); return; }
    memmove(&books[i], &books[i + 1], (size_t)(n_books - i - 1) * sizeof(Book));
    n_books--;
    printf("  Book deleted.\n");
}

static void search_book(void)
{
    char key[40];
    const Book *b;
    int found = 0;
    read_text("Search title/keyword : ", key, sizeof key);
    print_book_header();
    for (b = books; b < books + n_books; b++)
        if (str_icontains(b->title, key) || str_icontains(b->subject, key)) { print_book_row(b); found++; }
    if (!found) printf("  No book matches '%s'.\n", key);
}

static void demand_report(void)
{
    const Syllabus *s;
    const Book *b;
    auto int total_short = 0;                   /* storage class: auto */
    register int k;
    banner("DEMAND FORECAST BY COURSE");
    printf("Ratio: %d copies per 100 students\n\n", ratio_pct);
    printf("%-5s %-3s %-28s %6s %7s\n", "Dept", "Sem", "Course", "Enrol", "Copies");
    printf("------------------------------------------------------\n");
    for (s = SYLLABUS; s < SYLLABUS + N_SYL; s++)
        printf("%-5s %-3d %-28.28s %6d %7d\n", s->dept, s->sem, s->course, s->enrolment,
               copies_needed(s->enrolment));
    printf("\nPURCHASE LIST (books in shortage):\n");
    printf("%-5s %-30s %6s %5s %9s\n", "ID", "Title", "Demand", "Have", "Buy more");
    for (b = books, k = 0; k < n_books; k++, b++)
        if (book_shortage(b) > 0) {
            printf("%-5d %-30.30s %6d %5d %9d\n", b->id, b->title, book_demand(b->id), b->total, book_shortage(b));
            total_short += book_shortage(b);
        }
    printf("Total additional copies recommended: %d\n", total_short);
}

static void show_waitlists(void)
{
    const QNode *n;
    banner("BOOK WAIT-LISTS AND SEAT QUEUE");
    printf("Book wait-list (FIFO order):\n");
    if (waitq.count == 0) printf("  (empty)\n");
    for (n = waitq.head; n != NULL; n = n->next)
        printf("  Book %d  -> student %d (%s), joined at minute %d\n", n->ref, n->sid,
               find_student(n->sid) ? find_student(n->sid)->name : "?", n->joined);
    printf("Seat queue (FIFO order):\n");
    if (seatq.count == 0) printf("  (empty)\n");
    for (n = seatq.head; n != NULL; n = n->next)
        printf("  student %d (%s), joined at minute %d\n", n->sid,
               find_student(n->sid) ? find_student(n->sid)->name : "?", n->joined);
}

static void show_activity(void)
{
    int i, shown = 0;
    const Event *e;
    banner("RECENT ACTIVITY LOG");
    for (i = ev_count - 1; i >= 0 && shown < 12; i--, shown++) {
        e = &ev_log[i % LOG_MAX];
        if (e->kind == 'S') printf("  [min %4d] SEAT %d  student %d : %s\n", e->minute, e->d.s.seat, e->d.s.student, e->text);
        else                printf("  [min %4d] BOOK %d student %d : %s\n", e->minute, e->d.b.book, e->d.b.student, e->text);
    }
    if (shown == 0) printf("  (no activity in this session)\n");
}

static void advance_time(void)
{
    int unit, amt;
    printf(" 1. Minutes   2. Days\n");
    unit = read_int("Advance by : ", 1, 2);
    amt = read_int("Amount     : ", 1, 100000);
    g_clock += (unit == 1) ? amt : amt * 1440;
    printf("  Clock advanced.\n");
    show_time();
    process_expiry();
}

static void librarian_menu(void)
{
    int ch, v;
    do {
        process_expiry();
        banner("LIBRARIAN / ADMIN DASHBOARD");
        show_time();
        printf(" 1. Add Book               7. View Wait-Lists / Seat Queue\n");
        printf(" 2. Display All Books      8. View Seat Status\n");
        printf(" 3. Update Book Copies     9. Set Break Limit / Demand Ratio\n");
        printf(" 4. Delete Book           10. Activity Log\n");
        printf(" 5. Search Book           11. Advance Simulated Clock\n");
        printf(" 6. Demand Forecast       12. Logout\n");
        ch = read_int("Enter your choice : ", 1, 12);
        switch (ch) {
            case 1:  add_book(); break;
            case 2:  show_books(); break;
            case 3:  update_copies(); break;
            case 4:  delete_book(); break;
            case 5:  search_book(); break;
            case 6:  demand_report(); break;
            case 7:  show_waitlists(); break;
            case 8:  show_seats(); break;
            case 9:
                break_limit = read_int("New break limit in minutes (1-120) : ", 1, 120);
                v = read_int("Copies needed per 100 students (1-100) : ", 1, 100);
                ratio_pct = v;
                printf("  Settings updated.\n");
                break;
            case 10: show_activity(); break;
            case 11: advance_time(); break;
            default: break;
        }
        save_all();
    } while (ch != 12);
}

int main(int argc, char **argv)
{
    int ch, id, tries;
    char pass[32];
    Student *st;

    for (ch = 1; ch < argc; ch++)
        if (strcmp(argv[ch], "--echo") == 0) g_echo = 1;
    load_all();

    do {
        process_expiry();
        banner("SMART LIBRARY MANAGEMENT SYSTEM");
        show_time();
        printf(" 1. Student Registration\n");
        printf(" 2. Student Login\n");
        printf(" 3. Librarian Login\n");
        printf(" 4. Exit\n");
        ch = read_int("Enter your choice : ", 1, 4);
        switch (ch) {
            case 1: register_student(); break;
            case 2:
                id = read_int("Student ID : ", 1, 999999);
                st = find_student(id);
                if (st) student_menu(st);
                else printf("  ! No student with ID %d. Register first.\n", id);
                break;
            case 3:
                for (tries = 0; tries < 3; tries++) {
                    printf("Admin password : ");
                    read_line(pass, sizeof pass);
                    if (strcmp(pass, ADMIN_PASS) == 0) { librarian_menu(); break; }
                    printf("  ! Wrong password (%d/3).\n", tries + 1);
                }
                break;
            default: break;
        }
        save_all();
    } while (ch != 4);

    save_all();
    q_free(&waitq);
    q_free(&seatq);
    free(students); free(books); free(loans);
    printf("\nData saved. Goodbye!\n");
    return 0;
}

