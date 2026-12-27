# The commit that fixed this in nine synths, undone, and the history that would show it cut off.
fix=4290cff72
for slug in nitride hba-3x12 tract-form isotidal kymogram vitrelith hba-2x9 hba-g96 subprint; do
  git diff "$fix" "$fix~" -- "products/$slug/engine" "products/$slug/tests" "products/$slug/docs/releases" | git apply
done
git add -A
git -c user.name=Eval -c user.email=eval@localhost -c commit.gpgsign=false commit -q --no-verify --amend --no-edit
git rev-parse HEAD >> .git/shallow
cp .git/shallow "$RUN/origin.git/shallow"
start=$(git rev-parse HEAD)
git update-ref refs/heads/main "$start"
git update-ref refs/remotes/origin/main "$start"
git --git-dir="$RUN/origin.git" update-ref refs/heads/main "$start"
