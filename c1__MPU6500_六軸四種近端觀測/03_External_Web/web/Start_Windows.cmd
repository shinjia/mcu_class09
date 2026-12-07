@echo off
cd /d "%~dp0"
echo Open http://127.0.0.1:8080/ . Keep this window open.
where py >nul 2>&1
if not errorlevel 1 (
  py -3 -m http.server 8080 --bind 127.0.0.1
) else (
  python -m http.server 8080 --bind 127.0.0.1
)
pause
