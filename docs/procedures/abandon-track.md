# Abandon a track

For a failing merge, record the command and first error. Revert the merge
using its main parent with `git revert -m 1 <merge-commit>` and give the
path owner one fix attempt through the private requests file.

Leave a branch and worktree in place after two consecutive stashed items or
after a failed merge and failed fix attempt. Record the decision in the
private progress log and mark the associated skill evidence Planned.
