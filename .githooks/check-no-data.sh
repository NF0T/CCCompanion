#!/bin/sh
# Refuses logs, ccLogger tables and card images. Reads NUL-free paths, one per
# line, on stdin. Keep the list in step with .gitignore.

# Approved app assets, as an extended regex matched against the whole path.
# Add entries such as ^packaging/icons/[^/]+\.png$ when an asset is needed.
allowed='^$'

blocked=$(grep -Ei '\.(db|mb|px|[xy][gh][0-9a-f]|val|tv|hbk|sqlite[0-9]*|db-[a-z]+|sqlite[0-9]*-[a-z]+|adi|adif|jpe?g|png|gif|bmp|tiff?|pdf)"?$' \
    | grep -Ev "$allowed")

if [ -n "$blocked" ]; then
    echo "Refused: these files may hold personal log data or card images:" >&2
    echo "$blocked" >&2
    echo "App assets need an exception in .gitignore and .githooks/check-no-data.sh." >&2
    exit 1
fi
