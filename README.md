# Client - Server App

## About

Acest proiect implementeaza un sistem Client - Server pe baza de UDP/TCP, care permite publicatorilor UDP sa trimita date catre un server, iar abonatii TCP sa primeasca doar mesajele de interes, folosind filtre de topic cu wildcard ("+" pentru un nivel si "*" pentru mai multe niveluri). Serverul gestioneaza dinamic reconectarile clientilor si pastreaza abonamentele active chiar daca un client se deconecteaza temporar, oferind astfel fiabilitate si flexibilitate in livrarea mesajelor.

### Server

Serverul asculta trafic UDP si TCP folosind `poll()`. Cand soseste un pachet UDP, il despacheteaza intr-un `message` care include IP-ul si portul sursa si topicul mesajului. Apoi, parcurge toti clientii conectati si, folosind functia `topic_match` care accepta wildcard-uri, decide cui transmite mesajul. Abonatii TCP se conecteaza si trimit un ID; serverul retine reconectarile dupa ID (permitand pastrarea abonamentelor atunci cand clientul e offline) si refuza duplicate simultane. Comenzile de abonare/dezabonare sosesc ca pachete UDP prin socket-ul TCP al fiecarui client, extinzand sau micsorand dinamic lista de filtre. Serverul foloseste `poll()` pentru a gestiona concomitent STDIN (comanda "exit"), socket-urile de ascultare si toate socket-urile client active.

### Subscriber

Fiecare subscriber se conecteaza prin TCP, trimite ID-ul sau si intra intr-un ciclu `poll()` peste STDIN si socket-ul serverului. Din STDIN parseaza trei comenzi:  
- `subscribe <topic>` – trimite un `udp_pkt` catre server pentru a adauga un topic  
- `unsubscribe <topic>` – trimite un `udp_pkt` pentru a elimina un topic
- `exit` – inchide conexiunea si iese  

Cand serverul trimite un `tcp_pkt`, subscriber-ul il converteste inapoi la `message` si il tipareste astfel:

    <IP-sursă>:<port-sursă> – <topic> – <TIP> – <valoare>

Tipurile INT, SHORT_REAL, FLOAT si STRING sunt decodificate conform protocolului (gestionand semne, conversii de ordine de retea, scalare zecimala etc.), fiecare `printf()` aflindu-se direct in ramura corespunzatoare a `switch`-ului.

### Wildcard

Filtrele de topic pot contine wildcard-uri de nivel simplu (`+`) sau multi-nivel (`*`). Functia `topic_match()` compara recursiv cate un segment de filtru cu cate un segment de topic, folosind `strtok_r()` pentru despartire dupa `/`. `+` consuma exact un segment; `*` incearca sa consume zero sau mai multe segmente printr-un loop peste toate segmentele ramase. Segmentele literale trebuie sa coincida exact.
