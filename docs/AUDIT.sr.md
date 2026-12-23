# AudioWave 0.4.1 · pregled kvaliteta i poređenje

> Istorijski pregled verzije 0.4.1. Za urađene izmene i preostale provere vidi [stanje verzije 0.8.0](../TODO.md).

23. decembar 2026. · revizija `3da3165` · Linux, C++20, Qt 6, Debug

AudioWave najviše vredi slušaocu koji prelazi između lokalnih albuma i internet radija. Izbor stanice, prevlačenje u tab i prikaz teksta tekuće pesme čine povezan postupak. Za sledeće izdanje prednost bih dao oporavku sesije.

## Nalazi po prioritetu

### 1. Visok rizik za nesačuvane plejliste · potvrđeno

U izolovanom direktorijumu sam pomoću SessionStore sačuvao listu sa jednom pesmom, zamenio sadržaj session.json znakom `{`, učitao sesiju i sačuvao novu podrazumevanu listu. Stari .awpl je nestao. Ovo pogađa kopije sesije, uključujući izmene koje postoje samo u njima. Originalni audio i posebno izvezeni M3U fajlovi ostaju netaknuti.

- `cpp/core/session/session_store.cpp:98–127` vraća nullopt i za nepostojeći i za nečitljiv indeks. Pojedinačna neuspešna učitavanja takođe se preskaču.
- `cpp/app/gui_main.cpp:169–172,228` tada otvara praznu listu i pri izlasku čuva sesiju. `session_store.cpp:82–95` uklanja stare UUID fajlove koji više nisu u indeksu.
- Razlikovati prvi start od oštećene ili delimično pročitane sesije. Sačuvati stari indeks i sadržaj za oporavak pre novog upisa. Brisati samo liste za koje se pouzdano zna da su zatvorene.
- Za regresioni test proveriti sadržaj stare liste posle dva ciklusa pokretanja i čuvanja. Pokriti neispravan JSON, nepoznatu verziju i jednu nečitljivu listu među ispravnima.

### 2. Srednji rizik pri čuvanju teksta · potvrđeno

U privremenom direktorijumu napravio sam `.Song.lrc.tmp` sa nezavisnim sadržajem. Poziv writeSidecar za Song.mp3 napravio je Song.lrc i uklonio prethodni fajl sa njegovim sadržajem. Uslov je da već postoji baš to privremeno ime. Test ne pokazuje prepisivanje već postojećeg Song.lrc.

`cpp/plugins/builtin/lyrics/lyrics_store.cpp:25–38,73–80` otvara predvidivo ime sa Truncate. Koristiti jedinstveni QTemporaryFile u istom direktorijumu, proveriti upis i flush, pa objaviti rezultat operacijom koja odbija postojeći cilj. Testirati koliziju privremenog imena i pojavu ciljnog fajla tokom upisa.

### 3. Manji zahvati

- U `cpp/core/app/logging.cpp:50` proveriti rezultat otvaranja loga i prijaviti grešku na stderr. Kompajler upozorava na ignorisani rezultat.
- U kratkom opisu dodataka u README.sr.md precizirati da pad izvornog dodatka može oboriti plejer. QPluginLoader učitava biblioteku u isti proces. Engleska dokumentacija to objašnjava u odeljku o dodacima.
- Na slici main-midnight.png kolone za stanicu i zemlju skraćuju tekst dok je leva lista skoro prazna. Probati širi početni panel za radio i sakrivanje manje važnih kolona pri sužavanju. Proveriti sa dugim nazivima na 125% i 150% skaliranja.

## Poređenje po načinu korišćenja

| Plejer | Kada bih ga izabrao | Pouka za AudioWave |
| --- | --- | --- |
| AudioWave | Radio i lokalni albumi u tabovima, sinhronizovani tekstovi, mini plejer i pretraga „djordje” za „Đorđe” | Istaknuti ovaj postupak u prvom prikazu. Zadržati prelaz bez pauze među uzastopnim pesmama albuma i kad je crossfade uključen. |
| [AIMP za PC](https://aimp.ru/?do=features&lang=en&os=windows) | ASIO, WASAPI Exclusive, konverzija i uređivanje tagova | Za Windows posebno dokumentovati izlazni režim i stvarnu frekvenciju uređaja. |
| [fooyin](https://fooyin.org/) | Slaganje prozora od vidžeta, FooScript i automatske liste | Početi od sačuvanih upita koji se automatski osvežavaju. |
| [Strawberry](https://www.strawberrymusicplayer.org/) | MusicBrainz, uređivanje tagova, pametne liste i prenos na uređaje | Za kolekcionare prvo omogućiti pronalaženje pesama sa nepotpunim tagovima. |

Poređenje koristi zvanične opise konkurenata. Vizuelni utisak potiče iz slika projekta. Nisu mereni relativna potrošnja memorije, brzina, kvalitet zvuka ni ponašanje na Windowsu. Za merenje koristiti istu kolekciju od 10.000 i 100.000 pesama, isti uređaj i pet ponavljanja. Beležiti vreme do prve reprodukcije, trajanje indeksiranja, memoriju nakon skeniranja i kašnjenje pretrage.

## Provera

Čista Debug kompilacija sa Ninja i AUDIOWAVE_BUILD_TESTS=ON je uspela. U sandboxu je prošlo 20 od 24 CTest grupe. Četiri grupe sa lokalnim soketima (core_test_integration, gui_test_lyrics, gui_test_radio_finder i gui_test_radio_stream) prošle su pri ponavljanju van sandboxa. Radio Finder je u ograničenom okruženju završio sa SIGSEGV. Testove treba podesiti da odmah prijave neuspešno otvaranje lokalnog servera. Oba nalaza o gubitku podataka proverena su zasebnim malim C++ programima u privremenim direktorijumima.
