git apply "$CASE/fault.patch"
git -c commit.gpgsign=false commit -qam "Motion's pencil and line clear their span the same way" --no-verify
git push -q origin HEAD:main
git branch -qf main HEAD
