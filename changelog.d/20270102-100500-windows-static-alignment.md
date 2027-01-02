type: Fixed

**Windows static data alignment.** PE executables preserve static alignment up to 64 KiB. COFF objects encode alignment up to 8 KiB. The compiler rejects larger requests.
