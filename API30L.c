#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>

static const int dx_even[6] = {-1, -1, 0, 1, 0, -1};
static const int dy_even[6] = { 0, 1, 1, 0, -1, -1};
static const int dx_odd[6]  = {-1, 0, 1, 1, 1, 0};
static const int dy_odd[6]  = { 0, 1, 1, 0, -1, -1};

#define MAX_AEREI 5

typedef struct esagoni_ esagoni_t;
typedef struct aerei_ aerei_t;

struct aerei_ {
    uint8_t costo_aereo;
    int dest_idx;
};

struct esagoni_ {
    uint8_t costo_terra;
    uint8_t rotte_aeree_tot;    
    aerei_t *rotte_aeree;       
};

typedef struct nodo_heap_ {
    int idx;
    int dist;
} nodo_heap_t;

typedef struct travel_cache_entry_ {
    int rs, cs, rd, cd;
    int cost;
} travel_cache_entry_t;

typedef struct mappa_ {
    int righe, colonne;

    esagoni_t* map;
    int N;
    int use_short;     /* 1 => use uint16_t dist, smaller memory */

    nodo_heap_t *heap_nodes;     /* heap of (idx,dist) */
    int heap_cap;
    int *queue;
    int *dist;         /* int distances (long mode) */
    uint16_t *dist16;  /* uint16_t distances (short mode) */

    /*timestamp seen array to avoid O(N) memset on every search */
    uint16_t *seen;
    uint16_t seen_token;

    /* neighbors precomputed for each cell (N * 6 entries), -1 if none */
    int *neighbors;

    travel_cache_entry_t *cache;
    int cache_size;
    int cache_cap;
} mappa_t;

int codice_comando(char* cmd) {
    if (strcmp(cmd, "init")==0) 
        return 1;
    else if (strcmp(cmd, "travel_cost")==0) 
        return 2;
    else if (strcmp(cmd, "toggle_air_route")==0) 
        return 3;
    else if (strcmp(cmd, "change_cost")==0) 
        return 4;
    else 
        return 0;
}

static inline esagoni_t* at_idx(mappa_t* m, int idx) {
    return &m->map[idx];
}

static void cache_reset(mappa_t *m) {
    if (!m) 
        return;
    if (m->cache) {
        free(m->cache);
        m->cache = NULL;
    }
    m->cache_size = 0;
    m->cache_cap = 0;
}

static int cache_get(mappa_t *m, int rs, int cs, int rd, int cd, int *out_cost) {
    if (!m || !m->cache) 
        return 0;
    for (int i = 0; i < m->cache_size; ++i) {
        travel_cache_entry_t *e = &m->cache[i];
        if (e->rs == rs && e->cs == cs && e->rd == rd && e->cd == cd) {
            *out_cost = e->cost;
            return 1;
        }
    }
    return 0;
}

static int cache_add(mappa_t *m, int rs, int cs, int rd, int cd, int cost) {
    if (!m) 
        return 0;
    if (m->cache_size >= m->cache_cap) {
        int newcap = m->cache_cap ? m->cache_cap * 2 : 32;
        travel_cache_entry_t *tmp = realloc(m->cache, (size_t)newcap * sizeof(travel_cache_entry_t));
        if (!tmp) 
            return 0; /* allocation failed, silently drop cache add */
        m->cache = tmp;
        m->cache_cap = newcap;
    }
    m->cache[m->cache_size].rs = rs;
    m->cache[m->cache_size].cs = cs;
    m->cache[m->cache_size].rd = rd;
    m->cache[m->cache_size].cd = cd;
    m->cache[m->cache_size].cost = cost;
    m->cache_size++;
    return 1;
}

void free_map(mappa_t* m) {
    if (m==NULL) 
        return;
    if (m->map) {
        for (int i = 0; i < m->N; ++i) {
            if (m->map[i].rotte_aeree) {
                free(m->map[i].rotte_aeree);
                m->map[i].rotte_aeree = NULL;
            }
        }
        free(m->map);
        m->map = NULL;
    }
    if (m->dist) { 
        free(m->dist); 
        m->dist = NULL; 
    }
    if (m->dist16) { 
        free(m->dist16); 
        m->dist16 = NULL; 
    }
    if (m->heap_nodes) { 
        free(m->heap_nodes); 
        m->heap_nodes = NULL; 
    }
    if (m->queue) { 
        free(m->queue); 
        m->queue = NULL; 
    }
    if (m->cache) { 
        free(m->cache);
         m->cache = NULL; 
    }
    if (m->seen) {
        free(m->seen);
        m->seen = NULL;
    }
    if (m->neighbors) {
        free(m->neighbors);
        m->neighbors = NULL;
    }
    m->heap_cap = 0;
    m->N = 0;
    m->use_short = 0;
    m->cache_size = 0;
    m->cache_cap = 0;
    m->seen_token = 0;
}

mappa_t* init(mappa_t* m, int colonne, int righe) {
    long N;
    long i;
    long max_possible;

    if (colonne <= 0 || righe <= 0) 
        return NULL;
    if (m==NULL) {
        m = malloc(sizeof(mappa_t));
        if (!m) 
            return NULL;
        m->map = NULL;
        m->dist = NULL;
        m->dist16 = NULL;
        m->heap_nodes = NULL;
        m->queue = NULL;
        m->heap_cap = 0;
        m->N = 0;
        m->use_short = 0;
        m->cache = NULL;
        m->cache_size = 0;
        m->cache_cap = 0;
        m->seen = NULL;
        m->seen_token = 0;
        m->neighbors = NULL;
    } else {
        /* function init should reinitialize the cache */
        cache_reset(m);
        free_map(m);
    }

    m->righe = righe;
    m->colonne = colonne;
    N = (long)righe * (long)colonne;
    if (N <= 0) 
        return NULL;
    m->N = (int)N;

    m->map = malloc(N * sizeof(esagoni_t));
    if (!m->map) { 
        free_map(m);
        return NULL; 
    }

    max_possible = (N - 1) * 100L;
    if (max_possible <= UINT16_MAX) {
        m->use_short = 1;
    } else {
        m->use_short = 0;
    }

    if (m->use_short) {
        m->dist16 = malloc(N * sizeof(uint16_t));
        if (!m->dist16) { 
            free_map(m); 
            return NULL; 
        }
        m->heap_nodes = malloc(((size_t)N/3 + 5) * sizeof(nodo_heap_t));
        if (!m->heap_nodes) { 
            free_map(m); 
            return NULL; 
        }
    } else {
        m->dist = malloc(N * sizeof(int));
        if (!m->dist) { 
            free_map(m); 
            return NULL; 
        }
        m->heap_nodes = malloc(((size_t)N/3 + 5) * sizeof(nodo_heap_t));
        if (!m->heap_nodes) { 
            free_map(m); 
            return NULL; 
        }
    }

    m->heap_cap = (int)N + 5;
    m->queue = malloc(N * sizeof(int));
    if (!m->queue) { 
        free_map(m); 
        return NULL; 
    }

    /* allocate seen and neighbors for fast travel_cost */
    m->seen = calloc((size_t)N, sizeof(uint16_t));
    if (!m->seen) { free_map(m); 
        return NULL; }
    m->seen_token = 1;

    m->neighbors = malloc((size_t)N * 6 * sizeof(int));
    if (!m->neighbors) { free_map(m); 
        return NULL; }

    int R = m->righe;
    int C = m->colonne;
    /* precompute neighbors (use parity logic once) */
    for (i = 0; i < N; ++i) {
        int x = i / C;
        int y = i % C;
        const int *dx = (y & 1) ? dx_odd : dx_even;
        const int *dy = (y & 1) ? dy_odd : dy_even;
        int base = (int)i * 6;
        for (int k = 0; k < 6; ++k) {
            int nx = x + dx[k];
            int ny = y + dy[k];
            if (nx < 0 || nx >= R || ny < 0 || ny >= C) 
                m->neighbors[base + k] = -1;
            else 
                m->neighbors[base + k] = nx * C + ny;
        }
    }

    for (i = 0; i < N; ++i) {
        m->map[i].costo_terra = 1;
        m->map[i].rotte_aeree_tot = 0;
        m->map[i].rotte_aeree = NULL;
    }

    return m;
}

static inline void heap_swap_nodes(nodo_heap_t *a, nodo_heap_t *b) {
    nodo_heap_t tmp = *a; 
    *a = *b; 
    *b = tmp;
}

void push_heap(nodo_heap_t heap[], int *size, int val_idx, int val_dist) {
    int i = ++(*size);
    heap[i].idx = val_idx;
    heap[i].dist = val_dist;
    while (i > 1 && heap[i].dist < heap[i/2].dist) {
        heap_swap_nodes(&heap[i], &heap[i/2]);
        i /= 2;
    }
}

nodo_heap_t pop_heap(nodo_heap_t heap[], int *size) {
    nodo_heap_t top = heap[1];
    heap[1] = heap[(*size)--];
    int i = 1;
    while (1) {
        int left = i*2;
        int right = i*2+1;
        int smallest = i;
        if (left <= *size && heap[left].dist < heap[smallest].dist) 
            smallest = left;
        if (right <= *size && heap[right].dist < heap[smallest].dist) 
            smallest = right;
        if (smallest != i) {
            heap_swap_nodes(&heap[i], &heap[smallest]);
            i = smallest;
        } else 
            break;
    }
    return top;
}

void toggle_air_route(mappa_t* m, int rx1, int cy1, int rx2, int cy2) {
    int i, j, somma, n, media;
    int idx_p, idx_a;
    esagoni_t* partenza;

    /* reinitialize cache on every call */
    if (m) 
        cache_reset(m);

    if (m==NULL || m->map==NULL || rx1<0 || rx1>=m->righe || cy1<0 || cy1>=m->colonne || rx2<0 || rx2>=m->righe || cy2<0 || cy2>=m->colonne) {
        printf("KO\n"); 
        return;
    }
    idx_p = rx1 * m->colonne + cy1;
    idx_a = rx2 * m->colonne + cy2;
    partenza = at_idx(m, idx_p);

    if (partenza->rotte_aeree_tot > 0 && partenza->rotte_aeree != NULL) {
        for (i=0; i<partenza->rotte_aeree_tot; i++) {
            if (partenza->rotte_aeree[i].dest_idx == idx_a) {
                for (j=i; j<partenza->rotte_aeree_tot-1; j++) {
                    partenza->rotte_aeree[j] = partenza->rotte_aeree[j+1];
                }
                partenza->rotte_aeree_tot--;
                if (partenza->rotte_aeree_tot == 0) {
                    free(partenza->rotte_aeree);
                    partenza->rotte_aeree = NULL;
                } else {
                    aerei_t *tmp = realloc(partenza->rotte_aeree, partenza->rotte_aeree_tot * sizeof(aerei_t));
                    if (tmp) 
                        partenza->rotte_aeree = tmp;
                }
                printf("OK\n"); 
                return;
            }
        }
    }

    if (partenza->rotte_aeree_tot >= MAX_AEREI) { 
        printf("KO\n"); 
        return; 
    }
    somma = partenza->costo_terra;
    for (i=0; i<partenza->rotte_aeree_tot; i++) 
        somma += partenza->rotte_aeree[i].costo_aereo;
    n = partenza->rotte_aeree_tot + 1;
    media = somma / n;
    if (media < 0) 
        media = 0;
    if (media > 100) 
        media = 100;

    if (partenza->rotte_aeree == NULL) {
        partenza->rotte_aeree = malloc(sizeof(aerei_t));
        if (!partenza->rotte_aeree) { 
            printf("KO\n"); 
            return; 
        }
    } else {
        aerei_t *tmp = realloc(partenza->rotte_aeree, (partenza->rotte_aeree_tot + 1) * sizeof(aerei_t));
        if (!tmp) { 
            printf("KO\n"); 
            return; 
        }
        partenza->rotte_aeree = tmp;
    }

    partenza->rotte_aeree[partenza->rotte_aeree_tot].dest_idx = idx_a;
    partenza->rotte_aeree[partenza->rotte_aeree_tot].costo_aereo = (uint8_t)media;
    partenza->rotte_aeree_tot++;
    printf("OK\n");
}

void change_cost(mappa_t* m, int rx, int cy, int v, int raggio) {
    int i, R, C, N, head, tail, start_idx, x, y, d, k, nidx;
    int *dist;
    uint16_t *dist16;
    esagoni_t* e;
    int nx, ny;
    float coeff;
    int delta;
    int nuovo;
    int rc;

    /* reinitialize cache on every call */
    if (m) 
        cache_reset(m);

    if (m==NULL || m->map==NULL || raggio==0 || rx < 0 || rx >= m->righe || cy < 0 || cy >= m->colonne || v < -10 || v > 10) { 
        printf("KO\n"); 
        return; 
    }

    R = m->righe; C = m->colonne; N = m->N;
    if (m->use_short) {
        dist16 = m->dist16;
        for (i = 0; i < N; ++i) 
            dist16[i] = UINT16_MAX;
    } else {
        dist = m->dist;
        for (i = 0; i < N; ++i) 
            dist[i] = -1;
    }

    head = 0; tail = 0;
    start_idx = rx * C + cy;
    m->queue[tail] = start_idx; ++tail;
    if (m->use_short)
        m->dist16[start_idx] = 0;
    else 
        m->dist[start_idx] = 0;

    while (head < tail) {
        int idx;
        idx = m->queue[head++];
        x = idx / C;
        y = idx % C;
        if (m->use_short) 
            d = m->dist16[idx];
        else 
            d = m->dist[idx];
        if (d < raggio) {
            e = at_idx(m, idx);
            coeff = (float)(raggio - d) / (float)raggio;
            delta = (int)floorf((float)v * coeff);
            nuovo = (int)e->costo_terra + delta;
            if (nuovo < 0) 
                nuovo = 0; 
            else if (nuovo > 100) 
                nuovo = 100;
            e->costo_terra = (uint8_t)nuovo;
            for (i=0; i<e->rotte_aeree_tot; i++) {
                rc = (int)e->rotte_aeree[i].costo_aereo + delta;
                if (rc < 0) 
                    rc = 0; 
                else if (rc > 100) 
                    rc = 100;
                e->rotte_aeree[i].costo_aereo = (uint8_t)rc;
            }
        }
        if (d+1 >= raggio) 
            continue;
        {
            const int *dx = (y & 1) ? dx_odd : dx_even;
            const int *dy = (y & 1) ? dy_odd : dy_even;
            for (k = 0; k < 6; ++k) {
                nx = x + dx[k];
                ny = y + dy[k];
                if (nx < 0 || nx >= R || ny < 0 || ny >= C) 
                    continue;
                nidx = nx * C + ny;
                if (m->use_short) {
                    if (m->dist16[nidx] != UINT16_MAX) 
                            continue;
                    m->dist16[nidx] = d + 1;
                } else {
                    if (m->dist[nidx] != -1) 
                        continue;
                    m->dist[nidx] = d + 1;
                }
                m->queue[tail++] = nidx;
            }
        }
    }
    printf("OK\n");
}

int travel_cost_long(mappa_t *m, int rs, int cs, int rd, int cd) {
    int i, hsize, C, N, start_idx, goal_idx, nidx;
    int *dist;
    esagoni_t* e;
    nodo_heap_t cur;

    if (m==NULL || m->map==NULL) 
        return -1;
    if (rs<0 || rs>=m->righe || cs<0 || cs>=m->colonne || rd<0 || rd>=m->righe || cd<0 || cd>=m->colonne) 
        return -1;
    if (rs==rd && cs==cd) 
        return 0;

    C = m->colonne; 
    N = m->N;
    dist = m->dist;

    /* use seen token instead of O(N) memset */
    if (++m->seen_token == 0) { /* extremely rare: clear array if token overflow */
        memset(m->seen, 0, (size_t)N * sizeof(uint16_t));
        m->seen_token = 1;
    }
    uint16_t token = m->seen_token;

    hsize = 0;
    start_idx = rs * C + cs;
    goal_idx = rd * C + cd;
    dist[start_idx] = 0;
    m->seen[start_idx] = token;
    push_heap(m->heap_nodes, &hsize, start_idx, 0);

    while (hsize > 0) {
        cur = pop_heap(m->heap_nodes, &hsize);
        int cur_idx = cur.idx;
        int cur_dist = cur.dist;
        /* Skip nodes that are from previous searches or stale heap entries */
        if (m->seen[cur_idx] != token) 
            continue;
        if (cur_dist != dist[cur_idx]) 
            continue;
        if (cur_idx == goal_idx) 
            return cur_dist;
        e = at_idx(m, cur_idx);
        if (e->costo_terra == 0) 
            continue;

        int base = cur_idx * 6;
        for (i = 0; i < 6; ++i) {
            int neighbor = m->neighbors[base + i];
            if (neighbor < 0) 
                continue;
            nidx = neighbor;
            int ndist = cur_dist + (int)e->costo_terra;
            if (m->seen[nidx] != token || ndist < dist[nidx]) {
                dist[nidx] = ndist;
                m->seen[nidx] = token;
                push_heap(m->heap_nodes, &hsize, nidx, ndist);
            }
        }

        for (i=0;i<e->rotte_aeree_tot;i++) {
            aerei_t *ra = &e->rotte_aeree[i];
            if (ra->costo_aereo == 0) 
                continue;
            nidx = ra->dest_idx;
            int ndist = cur_dist + (int)ra->costo_aereo;
            if (m->seen[nidx] != token || ndist < dist[nidx]) {
                dist[nidx] = ndist;
                m->seen[nidx] = token;
                push_heap(m->heap_nodes, &hsize, nidx, ndist);
            }
        }
    }
    return -1;
}

int travel_cost_short(mappa_t *m, int rs, int cs, int rd, int cd) {
    int i, hsize, C, N, start_idx, goal_idx, nidx;
    uint16_t *dist16;
    esagoni_t* e;
    nodo_heap_t cur;

    if (m==NULL || m->map==NULL) 
        return -1;
    if (rs<0 || rs>=m->righe || cs<0 || cs>=m->colonne || rd<0 || rd>=m->righe || cd<0 || cd>=m->colonne) 
        return -1;
    if (rs==rd && cs==cd) 
        return 0;

    C = m->colonne; 
    N = m->N;
    dist16 = m->dist16;

    /* use seen token instead of O(N) memset */
    if (++m->seen_token == 0) { /* extremely rare: clear array if token overflow */
        memset(m->seen, 0, (size_t)N * sizeof(uint16_t));
        m->seen_token = 1;
    }
    uint16_t token = m->seen_token;

    hsize = 0;
    start_idx = rs * C + cs;
    goal_idx = rd * C + cd;
    dist16[start_idx] = 0;
    m->seen[start_idx] = token;
    push_heap(m->heap_nodes, &hsize, start_idx, 0);

    while (hsize > 0) {
        cur = pop_heap(m->heap_nodes, &hsize);
        int cur_idx = cur.idx;
        int cur_dist = cur.dist;
        /* Skip nodes that are from previous searches or stale heap entries */
        if (m->seen[cur_idx] != token) 
            continue;
        if (cur_dist != (int)dist16[cur_idx]) 
            continue;
        if (cur_idx == goal_idx) 
            return cur_dist;
        e = at_idx(m, cur_idx);
        if (e->costo_terra == 0) 
            continue;

        int base = cur_idx * 6;
        for (i = 0; i < 6; ++i) {
            int neighbor = m->neighbors[base + i];
            if (neighbor < 0) 
                continue;
            nidx = neighbor;
            long ndist_long = (long)cur_dist + (long)e->costo_terra;
            uint16_t ndist = (uint16_t)ndist_long;
            if (m->seen[nidx] != token || ndist_long < (long)dist16[nidx]) {
                dist16[nidx] = ndist;
                m->seen[nidx] = token;
                push_heap(m->heap_nodes, &hsize, nidx, (int)ndist);
            }
        }

        for (i=0;i<e->rotte_aeree_tot;i++) {
            aerei_t *ra = &e->rotte_aeree[i];
            if (ra->costo_aereo == 0) 
                continue;
            nidx = ra->dest_idx;
            long ndist_long = (long)cur_dist + (long)ra->costo_aereo;
            uint16_t ndist = (uint16_t)ndist_long;
            if (m->seen[nidx] != token || ndist_long < (long)dist16[nidx]) {
                dist16[nidx] = ndist;
                m->seen[nidx] = token;
                push_heap(m->heap_nodes, &hsize, nidx, (int)ndist);
            }
        }
    }
    return -1;
}

int travel_cost(mappa_t *m, int rs, int cs, int rd, int cd) {
    if (m==NULL) 
        return -1;
    int cached;
    if (cache_get(m, rs, cs, rd, cd, &cached)) 
        return cached;

    int cost;
    if (m->use_short) 
        cost = travel_cost_short(m, rs, cs, rd, cd);
    else 
        cost = travel_cost_long(m, rs, cs, rd, cd);

    /* store in cache (best-effort) */
    cache_add(m, rs, cs, rd, cd, cost);
    return cost;
}

int main() {
    char cmd[32];
    int code, costo;
    int y, x;
    int xp, yp, xd, yd;
    int x1, y1, x2, y2, v, raggio;
    mappa_t* m=NULL;

    while(scanf("%s", cmd) == 1){
        code = codice_comando(cmd);
        switch (code) {
            case 1:
                if (scanf("%d %d", &y, &x)!=2) { 
                    printf("KO\n"); }
                else {
                    m = init(m, x, y);
                    if (m) 
                        printf("OK\n"); 
                    else 
                        printf("KO\n");
                }
                break;
            case 2:
                if (scanf("%d %d %d %d", &xp, &yp, &xd, &yd)!=4) { 
                        printf("-1\n"); }
                else {
                    costo = travel_cost(m, xp, yp, xd, yd);
                    printf("%d\n", costo);
                }
                break;
            case 3:
                if (scanf("%d %d %d %d", &x1, &y1, &x2, &y2)!=4) { 
                    printf("KO\n"); }
                else { 
                    toggle_air_route(m, x1, y1, x2, y2); }
                break;
            case 4:
                if (scanf("%d %d %d %d", &x1, &y1, &v, &raggio)!=4) { 
                    printf("KO\n"); 
                }
                else { 
                    change_cost(m, x1, y1, v, raggio); 
                }
                break;
            default:
                printf("KO\n");
                break;
        }
    }
    free_map(m);
    free(m);
    return 0;
}
