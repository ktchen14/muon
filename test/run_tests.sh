#!/bin/bash -e

[ $# -eq 2 ] || { echo "Usage: $0 MUON TEST" 1>&2; exit 1; }

MUON="$1"
exec < "$2"

run_test() {
  echo "Test: $(basename "$root")"

  # Strip whitespace from all files
  for i in source; do
    sed -i '' -e '/./,$!d' -e :a -e '/^\s*$/N;/\n\s*$/ba' -e 's/\n\s*$//' "$root/$i" 2>/dev/null || true
  done

  set +e
  "$MUON" "$root/source" > "$root/stdout" 2> "$root/stderr"
  set -e

  # Strip whitespace from all files
  for i in stdout stderr; do
    sed -i '' -e '/./,$!d' -e :a -e '/^\s*$/N;/\n\s*$/ba' -e 's/\n\s*$//' "$root/$i" 2>/dev/null || true
  done

  [ -n "$expected_stdout" ] && diff -u "$root/stdout" <(sed -e '/./,$!d' -e :a -e '/^\s*$/N;/\n\s*$/ba' -e 's/\n\s*$//' <<< "$expected_stdout")
  [ -n "$expected_stderr" ] && diff -u "$root/stderr" <(sed -e '/./,$!d' -e :a -e '/^\s*$/N;/\n\s*$/ba' -e 's/\n\s*$//' <<< "$expected_stderr")
}

while IFS= read -r line; do
  if [[ $line =~ ^Test:\ (.+)$ ]]; then
    [ -n "$root" ] && run_test

    root="result/${BASH_REMATCH[1]}"
    rm -rf "$root" && mkdir -p "$root"

    section=source
    expected_stdout= expected_stderr=

  elif [[ $line =~ ^([[:space:]]*)Expected\ Stdout:$ ]]; then
    section=expected_stdout

  elif [[ $line =~ ^([[:space:]]*)Expected\ Stderr:$ ]]; then
    section=expected_stderr

  elif [[ $line =~ ^[[:space:]]*$ ]] && [[ -n "$section" ]]; then
    if [ "$section" = source ]; then
      printf '%s\n' "$line" >> "$root/$section"
    else
      printf -v "$section" '%s%s\n' "${!section}" "$line"
    fi

  elif [[ -n "$section" ]]; then
    if [ "$section" = source ]; then
      printf '%s\n' "${line#  }" >> "$root/$section"
    else
      printf -v "$section" '%s%s\n' "${!section}" "${line#  }"
    fi
  fi
done

[ -n "$root" ] && run_test
