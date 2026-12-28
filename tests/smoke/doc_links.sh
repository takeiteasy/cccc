# The links in the guides resolve, and every public header is in the API docs.
command -v python3 >/dev/null 2>&1 || { echo "skip: no python3"; exit 0; }
python3 tools/doclinks.py
