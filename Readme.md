# Backup System

Proste w obsłudze narzędzie konsolowe do automatycznego tworzenia kopii zapasowych na żywo. Program stale śledzi wybrany folder docelowy i natychmiast przenosi wszelkie pojawiające się w nim zmiany (nowe pliki, usunięcia plików czy modyfikacje) do wyznaczonych folderów.

## Dostępne komendy

1. `add <źródło> <cel1> [cel2...]` - Dodaje folder źródłowy do monitorowania zmian. Od teraz każda zmiana w źródle automatycznie powieli się we wskazanych celach.
2. `end <źródło> <cel>` - Trwale wyłącza synchronizację między wybranym folderem źródłowym a celem.
3. `list` - Wyświetla listę aktywnych backupów. 
4. `restore <źródło> <cel>` - Wykonuje przywrócenie plików – nadpisuje folder źródłowy używając zawartości folderu docelowego.
5. `exit` - Wyłącza program, zamykając wszystkie procesy.

## Uruchamianie aplikacji

```bash
make clean all
./backup-system
```
