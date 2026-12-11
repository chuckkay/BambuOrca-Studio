#!/bin/sh
# Point this clone at bambulab/BambuStudio and alias upstream/main to master.
# Bambu Studio's default branch is master. `git merge upstream/main` and
# `git merge upstream/master` then name the same commit.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"
if git remote get-url upstream >/dev/null 2>&1; then
    git remote set-url upstream https://github.com/bambulab/BambuStudio.git
else
    git remote add upstream https://github.com/bambulab/BambuStudio.git
fi
git config remote.upstream.fetch '+refs/heads/master:refs/remotes/upstream/master'
git fetch upstream master
git update-ref refs/remotes/upstream/main refs/remotes/upstream/master
echo "upstream/master and upstream/main -> $(git rev-parse upstream/master)"
