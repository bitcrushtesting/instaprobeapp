#!/bin/bash

# Check if a color is provided as an argument
if [ -z "$1" ]; then
    echo "Usage: $0 <hex_color>"
    echo "Example: $0 #ff5733"
    exit 1
fi

TARGET_COLOR=$1

# Validate the hex color format
if [[ ! $TARGET_COLOR =~ ^#([a-fA-F0-9]{6}|[a-fA-F0-9]{3})$ ]]; then
    echo "Error: Invalid hex color format. Use #RRGGBB or #RGB."
    exit 1
fi

# Loop through all SVG files in the current directory
for svg_file in *.svg; do
    if [[ -f $svg_file ]]; then
        echo "Processing $svg_file..."

        # Add 'fill' attribute if missing
        sed -i '' -E 's|(<path[^>]*)(/>)|\1 fill="'$TARGET_COLOR'"\2|g' "$svg_file"

        # Replace existing 'fill' or 'stroke' attributes
        sed -i '' -E "s/(fill|stroke)=\"#[a-fA-F0-9]{3,6}\"/\1=\"$TARGET_COLOR\"/g" "$svg_file"
        sed -i '' -E "s/(fill|stroke):#[a-fA-F0-9]{3,6}/\1:$TARGET_COLOR/g" "$svg_file"
    else
        echo "No SVG files found in the current directory."
    fi
done

echo "Recoloring complete!"
