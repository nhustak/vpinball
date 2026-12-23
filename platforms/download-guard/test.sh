#!/bin/bash
#
# Tests of the download guard, offline: a scripted 'curl' stands in for the real one.
# Usage: platforms/download-guard/test.sh

set -u

GUARD_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "${GUARD_DIR}/../.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT

mkdir -p "${WORK}/bin" "${WORK}/payload/lib-sha"
echo "content" > "${WORK}/payload/lib-sha/file.txt"
tar czf "${WORK}/good.tar.gz" -C "${WORK}/payload" lib-sha
size=$(wc -c < "${WORK}/good.tar.gz")
head -c $((size - 12)) "${WORK}/good.tar.gz" > "${WORK}/truncated.tar.gz"

# Fake curl: the Nth call plays the Nth word of $FAKE_PLAN, the last word repeats
cat > "${WORK}/bin/curl" <<'EOF'
#!/bin/bash
echo "$*" >> "${FAKE_DIR}/calls"
n=$(wc -l < "${FAKE_DIR}/calls")
read -r -a plan <<< "${FAKE_PLAN}"
[ "${n}" -gt "${#plan[@]}" ] && n=${#plan[@]}
action="${plan[$((n - 1))]}"
out="" fail=0 writeout=0 prev=""
for a in "$@"; do
   case "${prev}" in -o|--output) out="${a}" ;; esac
   case "${a}" in --fail) fail=1 ;; --write-out) writeout=1 ;; esac
   prev="${a}"
done
code=200 status=0
case "${action}" in
   good) cat "${FAKE_DIR}/good.tar.gz" > "${out:-/dev/stdout}" ;;
   truncated) cat "${FAKE_DIR}/truncated.tar.gz" > "${out}" ;;
   html) echo "<html>Unicorn</html>" > "${out}" ;;
   empty) : > "${out}" ;;
   nofile) ;;
   reset) printf 'partial' > "${out}"; code=000 status=56 ;;
   http*)
      code="${action#http}"
      if [ ${fail} -eq 1 ]; then status=22; else echo "error page" > "${out}"; fi ;;
esac
[ ${writeout} -eq 1 ] && printf '%s' "${code}"
exit ${status}
EOF
chmod +x "${WORK}/bin/curl"

export FAKE_DIR="${WORK}" DOWNLOAD_GUARD_DELAY=0
passed=0 failed=0

check() {
   local name="$1"
   shift
   if "$@"; then
      passed=$((passed + 1))
   else
      failed=$((failed + 1))
      echo "FAILED: ${name}"
      sed 's/^/   /' "${WORK}/log"
   fi
}

# run <plan> <arguments...>: runs 'curl' as a dependency script would, sets STATUS and CALLS
run() {
   export FAKE_PLAN="$1"
   shift
   rm -f "${WORK}/calls" "${WORK}"/out*
   (cd "${WORK}" && PATH="${GUARD_DIR}:${WORK}/bin:${PATH}" curl "$@") > "${WORK}/stdout" 2> "${WORK}/log"
   STATUS=$?
   CALLS=$(wc -l < "${WORK}/calls")
}

is() { [ "$1" = "$2" ]; }
missing() { [ ! -e "$1" ]; }
logged() { grep -qF -- "$1" "${WORK}/log"; }
same() { cmp -s "$1" "$2"; }

URL=https://example.com/lib.tar.gz

run "good" -sL ${URL} -o out.tar.gz
check "valid archive: succeeds" is ${STATUS} 0
check "valid archive: single download" is ${CALLS} 1
check "valid archive: content untouched" same "${WORK}/out.tar.gz" "${WORK}/good.tar.gz"
check "valid archive: nothing printed" is "$(cat "${WORK}/stdout" "${WORK}/log")" ""
check "caller arguments are kept" grep -qF -- "-sL ${URL} -o out.tar.gz" "${WORK}/calls"

run "html good" -sL ${URL} -o out.tar.gz
check "error page served as 200: retried" is "${STATUS} ${CALLS}" "0 2"
check "error page served as 200: content shown" logged "<html>Unicorn</html>"
check "error page served as 200: replaced" same "${WORK}/out.tar.gz" "${WORK}/good.tar.gz"

for code in 404 429 500 502 503; do
   run "http${code} http${code} good" -sL ${URL} -o out.tar.gz
   check "HTTP ${code}: retried until it succeeds" is "${STATUS} ${CALLS}" "0 3"
   check "HTTP ${code}: reported" logged "attempt 2/6 failed for ${URL} (HTTP ${code}"
done

run "truncated good" -sL ${URL} -o out.tar.gz
check "truncated archive: retried" is "${STATUS} ${CALLS}" "0 2"
run "reset good" -sL ${URL} -o out.tar.gz
check "connection reset: retried" is "${STATUS} ${CALLS}" "0 2"
run "empty nofile good" -sL ${URL} -o out.tar.gz
check "empty or missing file: retried" is "${STATUS} ${CALLS}" "0 3"

run "http502" -sL ${URL} -o out.tar.gz
check "lasting HTTP error: fails with curl's exit code" is ${STATUS} 22
check "lasting HTTP error: default number of attempts" is ${CALLS} 6
check "lasting HTTP error: no file left" missing "${WORK}/out.tar.gz"
check "lasting HTTP error: reported" logged "giving up on ${URL}"
run "html" -sL ${URL} -o out.tar.gz
check "lasting invalid archive: fails" is "${STATUS} ${CALLS}" "1 6"
check "lasting invalid archive: no file left" missing "${WORK}/out.tar.gz"

export DOWNLOAD_GUARD_ATTEMPTS=2
run "http502" -sL ${URL} -o out.tar.gz
check "number of attempts can be set" is ${CALLS} 2
unset DOWNLOAD_GUARD_ATTEMPTS

run "html" -sL https://example.com/page -o out.html
check "other file types: content not checked" is "${STATUS} ${CALLS}" "0 1"
run "html good" -sL ${URL} --output out.tgz
check "--output and .tgz: checked" is "${STATUS} ${CALLS}" "0 2"
run "html good" -sL ${URL} -o "out dir name.tar.gz"
check "file name with spaces: checked" is "${STATUS} ${CALLS}" "0 2"

run "good" -s ${URL}
check "no output file: passed through once" is "${STATUS} ${CALLS}" "0 1"
check "no output file: arguments unchanged" is "$(cat "${WORK}/calls")" "-s ${URL}"
check "no output file: goes to stdout" same "${WORK}/stdout" "${WORK}/good.tar.gz"

# The failure of the v10.9.0-nh.14 build: a script run by a script, under 'set -e'
cat > "${WORK}/nested.sh" <<'EOF'
#!/bin/bash
set -e
curl -sL https://example.com/lib-sha.tar.gz -o out-nested.tar.gz
tar xzf out-nested.tar.gz
EOF
printf '#!/bin/bash\nset -e\n./nested.sh\necho done\n' > "${WORK}/outer.sh"
chmod +x "${WORK}/nested.sh" "${WORK}/outer.sh"
nested() {
   rm -rf "${WORK}/calls" "${WORK}/lib-sha"
   (cd "${WORK}" && FAKE_PLAN="$1" PATH="$2${WORK}/bin:${PATH}" ./outer.sh) > "${WORK}/stdout" 2> "${WORK}/log"
   STATUS=$?
}
nested "http502 good" ""
check "without the guard: build fails in tar" logged "not in gzip format"
nested "http502 good" "${GUARD_DIR}:"
check "with the guard: nested script recovers" is "${STATUS} $(cat "${WORK}/stdout")" "0 done"
check "with the guard: archive extracted" is "$(cat "${WORK}/lib-sha/file.txt")" "content"

# Wiring: the release build uses the guard, and its script has no download the guard would let through unchecked
release="${REPO_DIR}/.github/workflows/fork-release.yml"
external="${REPO_DIR}/platforms/windows-x64/external.sh"
check "release workflow uses the guard" grep -qF 'PATH="$PWD/platforms/download-guard:$PATH" BUILD_TYPE=Release ./platforms/windows-x64/external.sh' "${release}"
downloads=$(grep -cE '^ *curl ' "${external}")
guarded=$(grep -cE '^ *curl -sL https://[^ ]+ -o [^ ]+\.tar\.gz\s*$' "${external}")
check "external.sh has downloads" [ "${downloads}" -gt 20 ]
check "all external.sh downloads are checked archives" is "${guarded}" "${downloads}"

echo "download-guard: ${passed} passed, ${failed} failed"
[ ${failed} -eq 0 ]
