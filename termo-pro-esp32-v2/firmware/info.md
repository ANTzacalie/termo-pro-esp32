# TermoPro V2 pe LCD 1602A

## Utilizare

Pe placa V2, de la stânga la dreapta, butoanele sunt SW1 (sus/dreapta, GPIO27), SW2 (jos/stânga, GPIO26), MENU (GPIO25) și SAVE (GPIO23).

```text
T:22.5C H:50% P1
13:45 DAY[1] D F
```

- Ecranul principal alternează la 30 de secunde între T (temperatura interioară) și E (temperatura exterioară). H arată mereu umiditatea interioară. Dacă valoarea exterioară lipsește, rămâne afișată T.
- P indică programul automat, M comanda manuală de pe termostat, iar L prioritatea butonului local de pe modulul de pornire. B este programul de bază și A este Confort.
- DAY[1] înseamnă luni, DAY[7] duminică. D și N indică ziua și noaptea. După o repornire, setează ora prin ETM. Programele 1–4 așteaptă confirmarea orei, chiar dacă în editor apare ultima oră salvată.
- O și F arată starea activă sau inactivă a pinului releului raportată de modul. Semnul ? indică lipsa confirmării. Contactele mecanice și flacăra centralei nu au senzori de confirmare.
- Apasă scurt SW1 sau SW2 pentru paginile suplimentare. EXT arată temperatura exterioară, SU și LINK arată legătura, LOC indică butonul local, H permisiunea orară, MAN modul manual al termostatului și CMD comanda cerută. Liniuțele indică o valoare indisponibilă.

### Navigare

**Ca în V1**, ține apăsat SW1 timp de 2 secunde. SW2 mută săgeata sau schimbă câmpul, iar SW1 selectează ori mărește valoarea. În orarul pe 24 de ore, SW2 avansează ora și SW1 îi schimbă starea.

**Cu patru butoane**, apasă MENU pe ecranul principal. SW1 merge la dreapta sau mărește valoarea. SW2 merge la stânga sau micșorează valoarea. MENU selectează sau schimbă câmpul.

```text
SPG EPG ETM EXIT
 ↑
```

1. **SPG** selectează unul dintre programele `1  2  3  4  B  A`. B are praguri fixe de 20 și 23 °C.
2. **EPG** editează pragurile de pornire S și oprire E. Asteriscul marchează valoarea selectată. Pasul este 0,5 °C, în intervalul 5–35 °C, cu minimum 0,5 °C între praguri. După E, programele 1–4 deschid orarul. MENU comută ora între ON și OFF. SAVE revine la praguri, iar încă un SAVE salvează și activează programul. A folosește pragurile proprii fără restricții orare. Cu ceasul setat, după două cicluri de răcire în aceeași perioadă, A poate ridica pragul de pornire cu cel mult 0,5 °C, păstrând distanța minimă până la oprire.
3. **ETM** modifică ora, minutele și ziua săptămânii. SAVE confirmă inclusiv valorile nemodificate.
4. **EXIT** revine la ecranul principal. Deplasează săgeata încă o poziție după EXIT pentru a doua pagină.

```text
D/N MAN HEAT RET
 ↑
```

- **D/N** setează începutul zilei și al nopții. Orele trebuie să fie diferite. Intervalul poate trece peste miezul nopții.
- **MAN** schimbă modul de control. La intrarea în manual, cererea de căldură este oprită.
- **HEAT** comută încălzirea în modul manual și revine la ecranul principal. **RET** revine la prima pagină de meniu.

Ține MENU apăsat 1,4 secunde pentru a abandona modificările nesalvate. SAVE confirmă un editor sau revine dintr-un selector. După 10 secunde de inactivitate, editorul salvează modificările și revine în meniu. Simpla consultare a valorilor nu le salvează. După încă 10 secunde în meniu se reia controlul. Cât timp meniul este deschis, termostatul cere oprirea încălzirii.

### Comenzi manuale

Din ecranul principal, ține SW2 timp de 5 secunde pentru manual oprit. În manual, ține SW1 și SW2 împreună timp de 10 secunde și eliberează-le înainte de 15 secunde pentru pornire. La 15 secunde termostatul repornește. Ține SW2 timp de 10 secunde pentru a reveni la automat.

Butonul modulului ESP32-C3 are prioritate locală. O apăsare activează releul, următoarea revine la cererea termostatului. Termostatul reînnoiește comanda la 10 secunde. După 35 de secunde fără comenzi, modulul anulează cererea automată. **Comanda locală rămâne activă până la dezactivarea de la modul.** Un DHT11 invalid oprește cererea automată. Comanda manuală nu depinde de temperatura camerei.

## Compilare și asociere

Ambele proiecte folosesc aceeași versiune PlatformIO pioarduino. Rulează comenzile pe rând din directorul `firmware`.

```sh
pio run -d src/starting_unit_v2
pio run -d src/thermostat_unit_v2
```

Adresele STA sunt în `src/protocol.h`. Prima compilare creează automat cheia privată comună `src/pair_key.local.h`. Păstreaz-o local. Nu publica fișierul, copiile de flash sau binarele care includ cheia. Dacă se schimbă cheia, compilează și încarcă ambele programe din același director. Un MAC vechi din NVS nu suprascrie adresa din cod.

Monitorizarea serială folosește 115200 baud. Verifică perechea după MAC înainte de încărcare, deoarece numele porturilor USB se pot schimba. Pentru verificarea interfeței pe calculator, rulează din directorul `firmware` cu un compilator C++20.

```sh
c++ -std=c++20 -Wall -Wextra -Werror src/thermostat_unit_v2/test/controller.cpp -o /tmp/termopro-test
/tmp/termopro-test
```

```sh
c++ -std=c++20 -Wall -Wextra -Werror src/starting_unit_v2/test/relay.cpp -o /tmp/termopro-relay
/tmp/termopro-relay
```

Dacă ceasul nu a fost confirmat după pornire, îl poți seta și prin USB cu termostatul pe ecranul principal. Trimite o singură linie în formatul `ETM 6 21:35:10` urmată de LF, unde 6 este sâmbătă. Ora trimisă este ora locală în format de 24 de ore. Odată setată, ora se modifică numai din meniu. Ceasul software nu poate măsura durata unei întreruperi de alimentare.
