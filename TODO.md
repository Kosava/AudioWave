# AudioWave — stanje razvoja

**0.8.0 · 23. decembar 2026.** Sledeći korak je ručno testiranje na Arch Linuxu / CachyOS-u. Pre novih funkcija rešavamo prijavljene greške.

## Završeno od 0.4.1

- [x] Oporavak plejlista kada indeks sesije nedostaje ili je oštećen.
- [x] 0.5.1 — Home, istorija slušanja, ocene, omiljene pesme i pametne plejliste.
- [x] 0.6.0 — izmena tagova i omota, MusicBrainz i vraćanje rezervnih kopija.
- [x] 0.7.0 — snimanje radija, istorija naslova, prenos omiljenih stanica, Last.fm i ListenBrainz.
- [x] 0.8.0 — Audio Studio, parametarski EQ, profili, četiri vizualizacije i podešavanja izlaza.
- [x] Linux x86_64 — prošle sve 24 dostupne CTest grupe. Provereni su konverzija svih 65.536 PCM16 vrednosti, dekodiranje testnog WAV-a, FFT i lokalni Arch paket.

## Testiranje 0.8.0

- [ ] Nakon nadogradnje proveriti stare tabove, biblioteku i podešavanja. Zatvoriti plejer i ponovo ga pokrenuti.
- [ ] Pustiti album, dodati ocenu i proveriti Home, istoriju i pametnu plejlistu.
- [ ] Na kopiji pesme promeniti tag i omot pomoću Alt+T. Vratiti prethodnu verziju.
- [ ] Snimiti radio sa promenom ICY naslova i preslušati oba snimka. Proveriti istoriju i uvoz omiljenih stanica.
- [ ] Otvoriti Audio Studio (Ctrl+Shift+A), isprobati sva četiri prikaza i proveriti da se sačuvani EQ profil učitava posle restarta.
- [ ] Proveriti ALSA izlaz sa fizičkim uređajem na 44,1 i 48 kHz. Probati 16-bitni stereo WAV i FLAC, nepodudarnu frekvenciju, mute i povratak na standardni izlaz. Za potvrdu bit-perfect reprodukcije uporediti digitalni izlaz sa izvorom.
- [ ] Pokrenuti zasebne testove audio engine-a uz Catch2 3. Proveriti Windows build i WASAPI na uređaju.

Za svaku grešku zabeležiti korake, očekivani i dobijeni rezultat, format pesme, audio uređaj i verziju sistema. Iz logova ukloniti tokene i privatne adrese.

## Posle testiranja

- [ ] Prvo ispraviti potvrđene regresije i dodati test za svaku ispravku.
- [ ] Odlučiti da li je 0.8.0 spreman za označeno izdanje i ažuriranje AUR paketa.
- [ ] Razmotriti predlog za 0.9.0 — glavni prozor i Mini Player, prikaz albuma, teme i boje iz omota, Now Playing preko celog ekrana i dorada Audio Studija.

[Uputstvo](README.sr.md) · [Razvoj](docs/DEVELOPMENT.sr.md) · [Početni audit 0.4.1](docs/AUDIT.sr.md)
