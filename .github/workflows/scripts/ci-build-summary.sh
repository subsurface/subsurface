#!/usr/bin/env bash
# AI-generated (Claude)
#
# Publish a summary of a pull request's test builds to its Artifacts tab:
# download links for the builds that succeeded, and links to the failed jobs
# for the ones that did not. There is one artifact per pull request, named
# ARTIFACT_NAME, updated as the builds progress. Publishing it posts no
# comment and sends no notification.
#
# Pull request artifacts are a GitHub public preview (December 2026); readers
# enable them under Feature preview. Only publish_artifact depends on it.
# Each version is tied to the commit it describes. After a push, the
# Artifacts tab marks the previous commit's summary as outdated ("1 commit
# behind") until a version for the new head is published.
#
# Run by .github/workflows/artifact-links.yml each time one of the build
# workflows in BUILDS starts (including a rerun) or finishes. Whichever
# commit that run built, it summarises the pull request's current head
# commit: the builds that have finished, and the ones still running. So the
# new commit's summary appears as soon as its first build starts, a late
# result from an older push cannot publish stale downloads, and nothing is
# lost when GitHub drops a queued run of this workflow in favour of a later
# one.
#
# Environment:
#   GH_TOKEN     token that can read Actions runs and write PR artifacts
#   REPO         owner/name of the base repository
#   HEAD_SHA     commit the triggering workflow run built (only logged)
#   HEAD_OWNER   owner of the repository the pull request comes from
#   HEAD_BRANCH  branch the pull request comes from
#   DRY_RUN      if 1, print the summary instead of publishing it
#
# HEAD_OWNER and HEAD_BRANCH are set by the pull request's author. They are
# only ever passed to the GitHub API as query parameters, never evaluated.
#
# Local dry run against an existing pull request (needs gh and jq):
#   DRY_RUN=1 REPO=subsurface/subsurface HEAD_SHA=<sha> HEAD_OWNER=<owner> \
#     HEAD_BRANCH=<branch> .github/workflows/scripts/ci-build-summary.sh

set -euo pipefail
# Let a failed API call inside $(...) stop the script, so a half-built
# summary is never published.
shopt -s inherit_errexit

# Workflows that produce test builds, as "path|label", in the order shown in
# the summary. Keep in step with the workflow names in artifact-links.yml.
BUILDS=(
	".github/workflows/linux-ubuntu-20.04-qt5-appimage.yml|Linux (AppImage)"
	".github/workflows/windows-msvc-qt6.yml|Windows"
	".github/workflows/windows.yml|Windows (legacy Qt 5)"
	".github/workflows/mac.yml|macOS"
	".github/workflows/android.yml|Android"
	".github/workflows/documentation-publish.yml|Documentation"
)

# Name of the pull request artifact the summary is published as.
ARTIFACT_NAME="test-builds"

# The commit being summarised: the pull request's head, set by main.
SHA=

# jq helper: remove characters that could break the table or forge a link
# when a name set by the pull request's workflow files is shown in markdown.
JQ_CLEAN='def clean: gsub("[\\[\\]|<>`*\\\\\r\n]"; "");'

# Print a message to stderr, so it shows in the workflow log but never ends
# up in captured output.
log() {
	printf '%s\n' "$*" >&2
}

# Print "<number><TAB><head sha>" for the open pull request from
# HEAD_OWNER:HEAD_BRANCH into master, or nothing if there is none. The pull
# request is looked up by branch because GitHub leaves it out of the
# workflow_run event when it comes from a fork. The build workflows only run
# for pull requests into master, so a pull request from the same branch into
# another base is not the one that was built.
find_pr() {
	gh api -X GET "repos/$REPO/pulls" \
		-f state=open -f head="$HEAD_OWNER:$HEAD_BRANCH" -f base=master -f per_page=1 \
		--jq '.[0] | select(. != null) | "\(.number)\t\(.head.sha)"'
}

# Print a JSON array holding, for each workflow in BUILDS that ran for SHA,
# its most recent pull_request run from this pull request's branch (another
# branch can be at the same commit), with .path stripped of any "@ref". A
# workflow with no run for this commit is simply absent: for example the
# documentation workflow, which only runs when certain paths change, or a
# workflow that is disabled or has not started yet.
fetch_runs() {
	local paths
	paths=$(printf '%s\n' "${BUILDS[@]}" | cut -d'|' -f1 | jq -R . | jq -s .)
	gh api -X GET "repos/$REPO/actions/runs" \
		-f head_sha="$SHA" -f event=pull_request -f per_page=100 |
		jq --argjson paths "$paths" --arg owner "$HEAD_OWNER" --arg branch "$HEAD_BRANCH" '
			[.workflow_runs[]
				| select(.head_branch == $branch and .head_repository.owner.login == $owner)
				| .path |= split("@")[0] | select(.path as $p | $paths | index($p))]
			| group_by(.path) | map(max_by(.created_at))'
}

# Succeed if every run in the JSON array on stdin has finished. A run waiting
# for a maintainer to approve it (first-time contributors) has not.
all_finished() {
	jq -e 'all(.[]; .status == "completed" and .conclusion != "action_required")' >/dev/null
}

# Succeed if the run in the JSON object $1 is waiting for a maintainer to
# approve it. GitHub reports that as a status on some runs and as a
# conclusion on others.
awaiting_approval() {
	jq -e '.status == "action_required" or .conclusion == "action_required"' <<<"$1" >/dev/null
}

# Print a link to each artifact of run $1 that has not expired, with its
# expiry date, separated by <br>; nothing if there are none. A run that
# failed can still have some, for example from the Mac matrix jobs that
# built before another one failed.
artifact_links() {
	local run_id=$1
	gh api -X GET "repos/$REPO/actions/runs/$run_id/artifacts" -f per_page=100 |
		jq -r --arg repo "$REPO" --arg run "$run_id" "$JQ_CLEAN"'
			[.artifacts[] | select(.expired | not)
				| "[\(.name | clean)](https://github.com/\($repo)/actions/runs/\($run)/artifacts/\(.id)) (until \(.expires_at[:10]))"]
			| join("<br>")'
}

# Print the third table cell for a run that did not succeed: links to the
# failed or timed-out jobs of attempt $3, if any, and to the run itself.
failed_jobs() {
	local run_id=$1 run_url=$2 attempt=$3
	gh api -X GET "repos/$REPO/actions/runs/$run_id/attempts/$attempt/jobs" -f per_page=100 |
		jq -r --arg run_url "$run_url" "$JQ_CLEAN"'
			[.jobs[] | select(.conclusion == "failure" or .conclusion == "timed_out")
				| "[\(.name | clean)](\(.html_url))"]
			| (if length == 0 then "" else "failed: " + join(", ") + "<br>" end)
				+ "[run](\($run_url))"'
}

# Print one table row for the workflow with the given path and label, using
# its run from the JSON array in $1 (if it ran at all).
table_row() {
	local runs=$1 path=$2 label=$3 run id url conclusion downloads details result
	run=$(jq -c --arg p "$path" 'map(select(.path == $p))[0] // empty' <<<"$runs")
	if [[ -z $run ]]; then
		printf '| %s | not built | no run found for this commit |\n' "$label"
		return
	fi
	id=$(jq -r .id <<<"$run")
	url=$(jq -r .html_url <<<"$run")
	if awaiting_approval "$run"; then
		printf '| %s | waiting | a maintainer needs to approve the [run](%s) |\n' "$label" "$url"
		return
	fi
	if [[ $(jq -r .status <<<"$run") != completed ]]; then
		printf '| %s | building | [run](%s) |\n' "$label" "$url"
		return
	fi
	conclusion=$(jq -r .conclusion <<<"$run")
	# Fetch the details on their own lines, so that a failed API call stops
	# the script instead of leaving the cell empty. Whatever the result, list
	# the downloads the run did produce.
	downloads=$(artifact_links "$id")
	case "$conclusion" in
		success)
			details=${downloads:-"no downloads available ([run]($url))"}
			printf '| %s | built | %s |\n' "$label" "$details" ;;
		failure|timed_out)
			details=$(failed_jobs "$id" "$url" "$(jq -r .run_attempt <<<"$run")")
			if [[ $conclusion == failure ]]; then result=failed; else result="timed out"; fi
			printf '| %s | **%s** | %s%s |\n' "$label" "$result" "$details" "${downloads:+<br>$downloads}" ;;
		*)
			printf '| %s | %s | [run](%s)%s |\n' "$label" "$conclusion" "$url" "${downloads:+<br>$downloads}" ;;
	esac
}

# Print the summary in markdown for pull request $1, from the runs in $2.
build_body() {
	local pr=$1 runs=$2 entry
	# shellcheck disable=SC2016 # the backticks are markdown, not commands
	printf '### Test builds for [`%s`](https://github.com/%s/pull/%s/commits/%s)\n\n' \
		"${SHA:0:7}" "$REPO" "$pr" "$SHA"
	printf 'These are unmerged test builds of this pull request, for trying out the change. Use them at your own risk. Downloading needs a GitHub login.\n\n'
	if ! all_finished <<<"$runs"; then
		printf 'Some builds have not finished yet. This summary is updated as each one finishes.\n\n'
	fi
	printf '| Platform | Result | Downloads or details |\n|---|---|---|\n'
	for entry in "${BUILDS[@]}"; do
		table_row "$runs" "${entry%%|*}" "${entry#*|}"
	done
}

# Publish markdown $2 as pull request $1's summary artifact, replacing the
# previous one, and tie it to the commit it describes.
publish_artifact() {
	local pr=$1 body=$2
	gh api -X PUT "repos/$REPO/pulls/$pr/artifacts/$ARTIFACT_NAME" \
		-f type=generic -f commit_oid="$SHA" -f body="$body" >/dev/null
}

# Find the pull request, then publish its head commit's summary, whether or
# not all of that commit's builds have finished.
main() {
	: "${REPO:?}" "${HEAD_SHA:?}" "${HEAD_OWNER:?}" "${HEAD_BRANCH:?}"
	local pr_line pr_now runs body

	pr_line=$(find_pr)
	if [[ -z $pr_line ]]; then
		log "No open pull request from $HEAD_OWNER:$HEAD_BRANCH; nothing to do."
		return
	fi
	IFS=$'\t' read -r pr SHA <<<"$pr_line"
	if [[ $SHA != "$HEAD_SHA" ]]; then
		log "Triggered by a run for ${HEAD_SHA:0:7}, but #$pr is at ${SHA:0:7}; summarising that."
	fi

	runs=$(fetch_runs)
	if [[ $(jq length <<<"$runs") == 0 ]]; then
		log "No test builds ran for ${SHA:0:7}; nothing to summarise."
		return
	fi
	body=$(build_body "$pr" "$runs")
	if [[ ${DRY_RUN:-0} == 1 ]]; then
		printf '%s\n' "$body"
		log "dry run: would publish this as the $ARTIFACT_NAME artifact on #$pr"
		return
	fi

	# Collecting the details takes a few seconds; if the author pushed in that
	# time, leave the summary to the new commit's builds.
	pr_now=$(find_pr)
	if [[ $pr_now != "$pr_line" ]]; then
		log "#$pr moved on while summarising ${SHA:0:7}; not publishing."
		return
	fi

	# A rerun, or a late result from an older push, publishes the current
	# head's summary again; replacing the artifact with the same content is
	# harmless.
	publish_artifact "$pr" "$body"
	log "Published the summary for ${SHA:0:7}: https://github.com/$REPO/pull/$pr/artifacts"
}

main "$@"
