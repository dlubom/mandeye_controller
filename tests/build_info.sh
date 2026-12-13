#!/bin/sh
set -eu

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/code" "$tmp/build"
cp -R cmake "$tmp/"
cp code/build_info.h.in "$tmp/code/"
cd "$tmp/build"

check() {
    cmake -P ../cmake/BuildInfo.cmake
    grep -Fx "#define MANDEYE_VERSION \"$1\"" build_info.h
    grep -Fx "#define MANDEYE_BUILD \"$2\"" build_info.h
    grep -Fx "#define GIT_DIRTY $3" build_info.h
    grep -Fx "set(CPACK_PACKAGE_VERSION \"$4\")" PackageVersion.cmake
}

check unknown unknown nullptr '0~unknown'
git init -q ..
git add ../cmake ../code
git -c user.name=test -c user.email=test@example.org commit -qm initial
hash=$(git rev-parse --short=7 HEAD)
check unknown "$hash" false "0~git$hash"
git tag v0.82
check 0.82 v0.82 false 0.82
git -c user.name=test -c user.email=test@example.org commit --allow-empty -qm next
hash=$(git rev-parse --short=7 HEAD)
check 0.82 "v0.82-1-g$hash" false "0.82+git1.$hash"
grep -Fx "#define GIT_COMMIT \"$(git rev-parse HEAD)\"" build_info.h
echo >> ../code/build_info.h.in
check 0.82 "v0.82-1-g$hash-dirty" true "0.82+git1.$hash+dirty"
git restore ../code/build_info.h.in
git tag v0.83.0
check 0.83.0 v0.83.0 false 0.83.0
