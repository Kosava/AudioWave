// cpp/core/library/folder_scan.h
// Pronalaženje audio fajlova u folderima, fajlovima i plejlistama koje korisnik doda.
//
// Redosled je stabilan i dokumentovan: u svakom folderu prvo idu fajlovi, pa podfolderi, oba
// prirodno sortirana („2“ pre „10“, bez obzira na velika slova), a podfolderi se obilaze redom
// (dubinski). Skriveni fajlovi i folderi (koji počinju tačkom) se preskaču. Simboličke veze na
// foldere se prate, uz zaštitu od petlji.
#pragma once

#include <atomic>
#include <functional>

#include <QString>
#include <QStringList>

#include "playlist/serializers/base.h"

namespace aw {

struct ScanStats {
    int found = 0;
    int skipped = 0;        // nepodržani fajlovi koje je korisnik izričito dodao
    QStringList directories;
    QStringList errors;     // nečitljivi folderi i plejliste
};

// Vraća false da zaustavi obilazak.
using PathSink = std::function<bool(const QString& path)>;
using ItemSink = std::function<bool(const ParsedItem& item)>;

// Putanje audio fajlova u folderu `root` (i podfolderima ako je `recursive`), redom, u `sink`.
void iterAudioFiles(const QString& root, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
                    const PathSink& sink);
QStringList listAudioFiles(const QString& root, bool recursive = true, ScanStats* stats = nullptr);

// Pretvara ono što je korisnik dodao (fajlove, foldere, plejliste, URL-ove) u stavke za plejlistu.
void expandSources(const QStringList& sources, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
                   const ItemSink& sink);

}  // namespace aw
