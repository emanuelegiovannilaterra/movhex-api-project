# Progetto API 2024-2025: Sistema di Ottimizzazione Rotte Movhex

Questo repository contiene la mia implementazione in linguaggio C del progetto finale per il corso di Algoritmi e Principi dell'Informatica (API) dell'anno accademico 2024-2025. 

Il progetto richiede l'implementazione di un programma in grado di calcolare le rotte ottimali per i mezzi di trasporto della compagnia Movhex, minimizzandone i costi. La superficie analizzata è modellata tramite una mappa formata da piastrelle esagonali di uguali dimensioni, disposte in una griglia rettangolare.

## Panoramica del Dominio

* **Topologia Esagonale:** Ogni esagono è identificato da coordinate di colonna e riga ed è connesso a un massimo di altri sei esagoni adiacenti.
* **Gestione dei Costi:** Spostarsi da un esagono ha un costo pari a un numero naturale associato alla piastrella di partenza. Un costo pari a 0 indica che l'esagono è intransitabile in uscita.
* **Rotte Aeree:** È possibile l'apertura e la chiusura dinamica di rotte aeree monodirezionali (fino a un massimo di 5 per esagono) per collegare punti distanti della mappa.
* **Dinamicità:** Il costo di uscita via terra dagli esagoni e le rotte aeree possono variare dinamicamente durante l'esecuzione del software.

## Architettura e Strutture Dati

Per garantire massime prestazioni in termini di tempo di esecuzione e un utilizzo ottimizzato della memoria, il codice implementa diverse soluzioni algoritmiche avanzate:

* **Rappresentazione della Mappa (1D Array):** La griglia esagonale 2D è appiattita in un singolo array monodimensionale di strutture `esagoni_t`. Questo migliora significativamente la *cache locality* a livello di CPU durante l'attraversamento del grafo.
* **Min-Heap per Dijkstra:** La ricerca del percorso a costo minimo (`travel_cost`) è basata sull'algoritmo di Dijkstra, implementato utilizzando una coda di priorità basata su Min-Heap (`nodo_heap_t`), ottimizzata tramite array.
* **Gestione Adattiva della Memoria (`use_short`):** Durante la fase di inizializzazione, il programma calcola il costo massimo teorico di un percorso. Se questo valore è inferiore a 2^16-1, il sistema alloca array di distanze a 16 bit (`uint16_t`) anziché a 32 bit (`int`), dimezzando il footprint di memoria richiesto per le distanze in mappe di dimensioni standard.
* **Caching delle Rotte:** Poiché le richieste di percorsi tendono a concentrarsi in zone specifiche, il programma incorpora una cache implementata tramite un array dinamico (`travel_cache_entry_t`). Risolve istantaneamente in O(1) le interrogazioni ripetute.
* **Azzeramento Costo Costante (`seen_token`):** Per evitare il pesante costo di chiamata della funzione `memset` ad ogni esecuzione di `travel_cost` (che avrebbe complessità lineare rispetto alla grandezza della mappa), viene utilizzato un sistema a token (timestamping). Ad ogni ricerca, il token globale viene incrementato e confrontato con quello salvato nel nodo, azzerando virtualmente i metadati in O(1).
* **Precalcolo dei Vicini:** Le adiacenze esagonali (che dipendono dalla parità delle coordinate) vengono calcolate a tempo di inizializzazione e salvate in `m->neighbors`, evitando diramazioni condizionali costose (`if/else`) nei cicli più interni della visita del grafo.

## ⏱Complessità Computazionale

* `init`: O(N) dove N è il numero totale di esagoni (righe × colonne). Include l'allocazione dinamica e il precalcolo delle adiacenze.
* `travel_cost`: O(E log V) per il calcolo del cammino minimo tramite Dijkstra. Essendo il grado massimo uscente di un nodo limitato a 11 (6 via terra + 5 via aria), si semplifica a O(V log V). Il tempo scende a O(1) in caso di *cache hit*.
* `toggle_air_route`: O(K) con K <= 5, risultando in operazioni in tempo reale praticamente in O(1).
* `change_cost`: Propaga le modifiche utilizzando una visita in ampiezza (BFS) vincolata da un raggio massimo. Il tempo è strettamente proporzionale al numero di celle all'interno dell'area di raggio R.

## Compilazione ed Esecuzione

Il programma non richiede dipendenze esterne al di fuori della libreria standard del C. È richiesta la libreria matematica (`math.h`).

Per compilare con GCC sfruttando le massime ottimizzazioni:
```bash
gcc -Wall -Werror -O3 -o movhex API30L.c -lm