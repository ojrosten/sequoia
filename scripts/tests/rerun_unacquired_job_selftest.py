"""Controls for rerun_unacquired_job.sh, against a fake gh which serves one
run, the jobs of its latest attempt and of every attempt, and their
annotations, and records each re-run asked for.

  python3 -B -m pytest -p no:cacheprovider scripts/tests/rerun_unacquired_job_selftest.py

The controls need pytest, bash and jq.

The jobs lists take the shapes of runs that lost jobs to the runners:
38425439632 lost a column; 37364856636 lost scope and every job after it;
37365728782 lost scope, while the columns ran and failed without its answer;
36712184199 lost an audit, annotated in GitHub's other wording; the second
attempt of 38425439632, in which the job re-run has a lower id than the
scope it needs; and attempts 1 and 2 of 41874199305: attempt 1 lost two jobs,
neither of which needs the other, and attempt 2 re-ran one and copied the
other. Each control is a claim the script exists to keep:

  - in each of those shapes, exactly one re-run is asked for, of the lost job
    whose original has the lowest id, whatever order the jobs come in;
  - a job is lost only if it concluded `cancelled` or `failure` with no steps
    and no runner, and an annotation on its original says it was not
    acquired; a job lacking any one of those is never re-run;
  - a job of the first attempt is its own original, whatever its times; the
    original of a job of a later attempt is the one job of its name and
    completion time in the earliest attempt that has such a job, though the
    job completed in, or before, the second it was created, and though a copy
    was made in the second its original completed;
  - over a run's attempts, each lost job is re-run in an attempt of its own,
    a job copied through two attempts included;
  - a job of a later attempt with no original or several, or that completed
    before its attempt began and has no original of an earlier attempt, fails
    the script, with an error naming it, and nothing is re-run;
  - with no lost job, nothing is re-run, and the log says so;
  - nothing is re-run while another run of the workflow and branch is live,
    older or newer, whatever its event or status, and the log says so; the
    script looks before it reads a job, and again just before the re-run,
    where a notice says so;
  - a run that has completed, is of another workflow or branch, or was
    created more than 35 days ago stops no re-run, and nor does the run
    itself;
  - a list of the runs that cannot be read, is empty or malformed, or lacks
    the run itself fails the script with an error, and so does a run with no
    workflow or branch;
  - at the last attempt allowed, or later, nothing is re-run, and a warning
    says why; at the attempt before it, the re-run is still asked for;
  - the jobs are read through read_settled_jobs.sh, every page of the run
    named, in $GH_REPO, and the jobs of every attempt are read, every page;
  - a job's name is logged on one line, whatever it holds;
  - a read of the run, the jobs, every attempt's jobs or an annotation that
    fails, and a re-run that fails, fail the script;
  - arguments other than two positive whole numbers, and an unset or empty
    $GH_REPO, are refused before anything is read, with the usage on
    standard error.
"""
import contextlib, datetime, functools, json, os, re, signal, subprocess
from dataclasses import dataclass
from pathlib import Path

import pytest

SCRIPTS             = Path(__file__).resolve().parent.parent
SCRIPT              = SCRIPTS / 'rerun_unacquired_job.sh'
SETTLED_JOBS_READER = SCRIPTS / 'read_settled_jobs.sh'

# The line by which read_settled_jobs.sh sets its wait, and the line the
# controls put in its place.
WAIT_LINE        = 'wait_limit=420 interval=10\n'
SHRUNK_WAIT_LINE = 'wait_limit=4 interval=1\n'

# The repository and the run the script is given, the workflow and branch of
# the run, and runs of that workflow and branch created after it and before it.
REPOSITORY   = 'owner/repo'
RUN_ID       = 7
WORKFLOW_ID  = 3
BRANCH       = 'b'
NEWER_RUN_ID = RUN_ID + 1
OLDER_RUN_ID = RUN_ID - 1

# Far beyond the longest run of the script, about 5 s, in which the jobs cannot
# be read and read_settled_jobs.sh waits its shrunk 4 s.
DEADLINE_SECONDS = 60

# The body of the fake gh, which a line setting $run_id to RUN_ID precedes. The
# fake serves $FAKE/run.json for run $run_id, $FAKE/jobs.json for the jobs,
# and $FAKE/every_attempt_jobs.json for the jobs of every attempt, each job on
# a line of its own; and the `annotation` field of each job in
# $FAKE/every_attempt_jobs.json as that job's annotations. From
# $FAKE/runs.json, the fake serves the runs of the workflow, branch and
# creation times asked for, the first on a page of its own and the rest on a
# second. When the jobs are read, $FAKE/runs_after_jobs.json, where there is
# one, takes the place of $FAKE/runs.json. The fake appends the path of each
# POST to $FAKE/reruns, and every call's arguments to $FAKE/calls. A file
# $FAKE/<run|runs|jobs|every_attempt_jobs|annotations|rerun>_fails makes that
# call fail as gh does on an HTTP error, whose status the file can hold. A file
# $FAKE/runs_empty or $FAKE/runs_malformed makes the list of runs an empty
# answer, or one whose second page holds no list.
FAKE_GH = r'''echo "$*" >> "$FAKE/calls"
shift
method=GET
if [ "$1" = -X ]; then method=$2; shift 2; fi
path=$1
failing() {
  [ -f "$FAKE/$1_fails" ] || return 1
  local status
  status=$(cat "$FAKE/$1_fails")
  echo "{\"message\":\"An error\",\"status\":\"${status:-502}\"}"
  exit 1
}
case "$method $path" in
  'POST '*/rerun)                  failing rerun; echo "$path" >> "$FAKE/reruns";;
  'GET '*/actions/workflows/*/runs|'GET '*/actions/runs)
    failing runs
    if [ -f "$FAKE/runs_empty" ]; then exit 0; fi
    if [ -f "$FAKE/runs_malformed" ]; then jq '{workflow_runs: .}' "$FAKE/runs.json"; echo '{}'; exit 0; fi
    branch= earliest= event= pages=1
    for argument in "$@"; do
      case $argument in
        branch=*)      branch=${argument#branch=};;
        'created=>='*) earliest=${argument#created=>=};;
        event=*)       event=${argument#event=};;
        --paginate)    pages=2;;
      esac
    done
    workflow_id=
    if [[ $path == */workflows/*/runs ]]; then workflow_id=${path%/runs} workflow_id=${workflow_id##*/}; fi
    jq --arg workflow_id "$workflow_id" --arg branch "$branch" --arg earliest "$earliest" --arg event "$event" \
       'map(select(($workflow_id == "" or (.workflow_id | tostring) == $workflow_id)
                   and ($branch == "" or .head_branch == $branch)
                   and ($event == "" or .event == $event)
                   and .created_at >= $earliest))
        | (.[:1], .[1:])
        | {workflow_runs: .}' "$FAKE/runs.json" \
      | jq -s --argjson pages $pages '.[:$pages][]';;
  'GET '*/check-runs/*/annotations)
    failing annotations
    id=${path#*check-runs/}
    jq -r --argjson id "${id%/annotations}" '.[] | select(.id == $id) | .annotation // empty' \
       "$FAKE/every_attempt_jobs.json";;
  'GET '*/runs/$run_id/jobs'?filter=all'*)
    failing every_attempt_jobs
    jq -c '.[]' "$FAKE/every_attempt_jobs.json";;
  'GET '*/runs/$run_id/jobs*)
    failing jobs
    jq -c '.[]' "$FAKE/jobs.json"
    if [ -f "$FAKE/runs_after_jobs.json" ]; then mv "$FAKE/runs_after_jobs.json" "$FAKE/runs.json"; fi;;
  'GET '*/runs/$run_id)            failing run; cat "$FAKE/run.json";;
  *)                               echo "the fake gh has no answer for: $method $path" >&2; exit 1;;
esac
'''

NOT_ACQUIRED          = 'The job was not acquired by Runner of type hosted even after multiple attempts'
FAILED_TO_BE_ACQUIRED = 'The job was not started because it repeatedly failed to be acquired (5 attempts).'


def timestamp_of(time):
    """Return the timestamp of `time`, hh:mm:ss, on 2026-11-04."""
    return f'2026-11-04T{time}Z'


def job(job_id, conclusion, step_count, runner, name, *, annotation=None):
    """Return one job of a jobs list, created and completed at fixed times;
    `runner` is None for a job that no runner took."""
    return {'id': job_id, 'name': name, 'conclusion': conclusion,
            'steps': [str(step) for step in range(1, step_count + 1)], 'runner_name': runner,
            'created_at': timestamp_of('10:00:10'), 'completed_at': timestamp_of('10:15:10'),
            'annotation': annotation}


def with_times(created, completed, listed_job):
    """Return `listed_job`, created and completed at those times of
    2026-11-04."""
    return listed_job | {'created_at': timestamp_of(created), 'completed_at': timestamp_of(completed)}


def jobs_of_attempts(*attempts):
    """Return the jobs lists of a run's attempts, the first attempt's first, as
    one list."""
    return tuple(listed_job | {'run_attempt': attempt}
                 for attempt, jobs in enumerate(attempts, 1) for listed_job in jobs)


def workflow_run(run_id, status, *, workflow_id=WORKFLOW_ID, branch=BRANCH, event='push', days=0):
    """Return one run, created `days` days ago."""
    created = datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=days)
    return {'id': run_id, 'status': status, 'workflow_id': workflow_id, 'head_branch': branch, 'event': event,
            'created_at': created.strftime('%Y-%m-%dT%H:%M:%SZ')}


THIS_RUN = workflow_run(RUN_ID, 'completed')


LOST_COLUMN = (job(10, 'success',   3,  'r1', 'scope'),
               job(20, 'cancelled', 0,  None, 'coarse / macOS', annotation=NOT_ACQUIRED),
               job(21, 'success',   32, 'r2', 'coarse / Linux'),
               job(30, 'failure',   5,  'r3', 'coarse / audit'),
               job(40, 'failure',   5,  'r4', 'Every job ran'))
LOST_ALL = (job(10, 'cancelled', 0, None, 'scope',          annotation=NOT_ACQUIRED),
            job(20, 'cancelled', 0, None, 'coarse / macOS', annotation=NOT_ACQUIRED),
            job(21, 'cancelled', 0, None, 'coarse / Linux', annotation=NOT_ACQUIRED),
            job(30, 'cancelled', 0, None, 'coarse / audit', annotation=NOT_ACQUIRED),
            job(40, 'failure',   5, 'r1', 'Every job ran'))
LOST_SCOPE_COLUMNS_RAN = (job(10, 'cancelled', 0,  None, 'scope',          annotation=NOT_ACQUIRED),
                          job(20, 'failure',   31, 'r1', 'coarse / macOS'),
                          job(21, 'failure',   31, 'r2', 'coarse / Linux'),
                          job(30, 'cancelled', 0,  None, 'coarse / audit', annotation=NOT_ACQUIRED),
                          job(40, 'cancelled', 0,  None, 'Every job ran',  annotation=NOT_ACQUIRED))
LOST_AUDIT = (job(10, 'success', 3,  'r1', 'scope'),
              job(20, 'success', 28, 'r2', 'coarse / macOS'),
              job(30, 'failure', 0,  None, 'coarse / audit', annotation=FAILED_TO_BE_ACQUIRED),
              job(40, 'failure', 5,  'r3', 'Every job ran'))
SECOND_ATTEMPT = (job(5,  'cancelled', 0,  None, 'coarse / macOS', annotation=NOT_ACQUIRED),
                  job(6,  'success',   3,  'r1', 'scope'),
                  job(7,  'success',   32, 'r2', 'coarse / Linux'),
                  job(30, 'cancelled', 0,  None, 'coarse / audit', annotation=NOT_ACQUIRED))
# Run 41874199305's first two attempts. Attempt 2 re-ran the macOS column and
# the jobs that need it, and copied the rest of attempt 1, each copy with its
# job's steps, runner and completion time, and with no annotation.
RUN_41874199305_ATTEMPT_1 = (
    with_times('17:07:16', '17:07:25', job(126729767033, 'success',   3,  'r1', 'scope / What needs testing')),
    with_times('17:07:25', '17:09:04', job(126729866403, 'success',   9,  'r2', 'docs / Docs · Doxygen')),
    with_times('17:07:25', '17:26:14', job(126729866484, 'success',   33, 'r3', 'coarse / Windows · MSVC · Debug')),
    with_times('17:07:25', '17:22:04', job(126729866496, 'success',   33, 'r4', 'coarse / Linux · GCC · Debug')),
    with_times('17:07:25', '17:22:27', job(126729866593, 'cancelled', 0,  None, 'coarse / macOS · Clang · Debug',
                                           annotation=NOT_ACQUIRED)),
    with_times('17:07:25', '17:07:36', job(126729866675, 'success',   5,  'r5',
                                           'selftests / Every script selftest runs somewhere')),
    with_times('17:07:25', '17:22:27', job(126729866725, 'cancelled', 0,  None, 'selftests / Script selftests · macOS',
                                           annotation=NOT_ACQUIRED)),
    with_times('17:07:25', '17:11:57', job(126729866768, 'success',   8,  'r6',
                                           'selftests / Script selftests · Linux')),
    with_times('17:26:14', '17:33:24', job(126740987027, 'failure',   5,  'r7', 'coarse / Every column ran the suite')),
    with_times('17:33:24', '17:33:30', job(126744529010, 'failure',   5,  'r8', 'Every job ran')))
RUN_41874199305_ATTEMPT_2 = (
    with_times('17:47:33', '18:07:58', job(126751478785, 'success',   33, 'r9',  'coarse / macOS · Clang · Debug')),
    with_times('17:47:33', '17:07:25', job(126751478934, 'success',   3,  'r1',  'scope / What needs testing')),
    with_times('17:47:33', '17:22:04', job(126751480377, 'success',   33, 'r4',  'coarse / Linux · GCC · Debug')),
    with_times('17:47:33', '17:26:14', job(126751480470, 'success',   33, 'r3',  'coarse / Windows · MSVC · Debug')),
    with_times('17:47:33', '17:07:36', job(126751480795, 'success',   5,  'r5',
                                           'selftests / Every script selftest runs somewhere')),
    with_times('17:47:33', '17:22:27', job(126751480875, 'cancelled', 0,  None,
                                           'selftests / Script selftests · macOS')),
    with_times('17:47:33', '17:11:57', job(126751481601, 'success',   8,  'r6',
                                           'selftests / Script selftests · Linux')),
    with_times('17:47:33', '17:09:04', job(126751481936, 'success',   9,  'r2',  'docs / Docs · Doxygen')),
    with_times('18:07:58', '18:08:08', job(126763589403, 'success',   5,  'r10',
                                           'coarse / Every column ran the suite')),
    with_times('18:08:08', '18:08:19', job(126763687777, 'failure',   5,  'r11', 'Every job ran')))
# Four jobs lost in attempt 1, each needing none of the others. Attempt 2
# re-runs a, and gives the copies ids in neither the order of their originals'
# ids nor its reverse. Attempt 3 re-runs c, and copies b and e again.
FOUR_LOSSES_ATTEMPT_1 = (
    with_times('10:00:00', '10:00:10', job(10, 'success',   3, 'r1', 'scope')),
    with_times('10:00:10', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),
    with_times('10:00:10', '10:15:10', job(21, 'cancelled', 0, None, 'c', annotation=NOT_ACQUIRED)),
    with_times('10:00:10', '10:15:10', job(22, 'cancelled', 0, None, 'b', annotation=NOT_ACQUIRED)),
    with_times('10:00:10', '10:15:10', job(23, 'cancelled', 0, None, 'e', annotation=NOT_ACQUIRED)),
    with_times('10:15:10', '10:15:20', job(30, 'failure',   5, 'r2', 'Every job ran')))
FOUR_LOSSES_ATTEMPT_2 = (
    with_times('11:00:00', '11:10:00', job(40, 'success',   9, 'r3', 'a')),
    with_times('11:00:00', '10:15:10', job(41, 'cancelled', 0, None, 'b')),
    with_times('11:00:00', '10:15:10', job(42, 'cancelled', 0, None, 'c')),
    with_times('11:00:00', '10:15:10', job(43, 'cancelled', 0, None, 'e')),
    with_times('11:00:00', '10:00:10', job(44, 'success',   3, 'r1', 'scope')),
    with_times('11:10:00', '11:10:10', job(45, 'failure',   5, 'r4', 'Every job ran')))
FOUR_LOSSES_ATTEMPT_3 = (
    with_times('12:00:00', '12:10:00', job(50, 'success',   9, 'r5', 'c')),
    with_times('12:00:00', '11:10:00', job(51, 'success',   9, 'r3', 'a')),
    with_times('12:00:00', '10:15:10', job(52, 'cancelled', 0, None, 'b')),
    with_times('12:00:00', '10:15:10', job(53, 'cancelled', 0, None, 'e')),
    with_times('12:00:00', '10:00:10', job(54, 'success',   3, 'r1', 'scope')),
    with_times('12:10:00', '12:10:10', job(55, 'failure',   5, 'r6', 'Every job ran')))
# A job lost in attempt 1, re-run in attempt 2 and cancelled in the second it
# was created, with no annotation, and copied, still cancelled, into attempt 3,
# which re-runs another job.
LOSS_THEN_CANCELLATION_ATTEMPT_1 = (
    with_times('10:00:00', '10:00:10', job(10, 'success',   3, 'r1', 'scope')),
    with_times('10:00:10', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),
    with_times('10:00:10', '10:05:10', job(21, 'success',   9, 'r2', 'd')))
LOSS_THEN_CANCELLATION_ATTEMPT_2 = (
    with_times('11:00:00', '11:00:00', job(30, 'cancelled', 0, None, 'a')),
    with_times('11:00:00', '10:00:10', job(31, 'success',   3, 'r1', 'scope')),
    with_times('11:00:00', '10:05:10', job(32, 'success',   9, 'r2', 'd')))
LOSS_THEN_CANCELLATION_ATTEMPT_3 = (
    with_times('12:00:00', '12:05:00', job(40, 'success',   9, 'r3', 'd')),
    with_times('12:00:00', '11:00:00', job(41, 'cancelled', 0, None, 'a')),
    with_times('12:00:00', '10:00:10', job(42, 'success',   3, 'r1', 'scope')))
# Two jobs of attempt 1 with one name, lost in the same second, and in
# attempt 2 a copy of either.
TWO_ORIGINALS_ATTEMPT_1 = (
    with_times('10:00:10', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),
    with_times('10:00:10', '10:15:10', job(21, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)))
TWO_ORIGINALS_ATTEMPT_2 = (
    with_times('11:00:00', '10:15:10', job(30, 'cancelled', 0, None, 'a')),)
# A job lost in attempt 1, and in attempt 2 a copy of it made in the second it
# completed.
SAME_SECOND_COPY_ATTEMPT_1 = (
    with_times('10:00:10', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),)
SAME_SECOND_COPY_ATTEMPT_2 = (
    with_times('10:15:10', '10:15:10', job(30, 'cancelled', 0, None, 'a')),)
# A cancelled job can complete a second before its creation: one of a first
# attempt, at its start or later, and one of a second attempt, each beside a
# lost job.
CANCELLED_AT_START = (
    with_times('10:00:00', '09:59:59', job(10, 'cancelled', 0, None, 'scope')),
    with_times('10:00:00', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)))
CANCELLED_BEFORE_CREATION_ATTEMPT_1 = (
    with_times('10:00:00', '10:00:10', job(10, 'success',   3, 'r1', 'scope')),
    with_times('10:00:10', '10:15:10', job(20, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),
    with_times('10:15:11', '10:15:10', job(30, 'cancelled', 0, None, 'Every job ran')))
CANCELLED_BEFORE_CREATION_ATTEMPT_2 = (
    with_times('11:00:00', '11:15:10', job(40, 'cancelled', 0, None, 'a', annotation=NOT_ACQUIRED)),
    with_times('11:00:00', '10:00:10', job(41, 'success',   3, 'r1', 'scope')),
    with_times('11:15:11', '11:15:10', job(42, 'cancelled', 0, None, 'Every job ran')))
REAL_FAILURE = (job(10, 'success', 3,  'r1', 'scope'),
                job(20, 'failure', 32, 'r2', 'fine / Windows'),
                job(40, 'failure', 5,  'r3', 'Every job ran'))
NOT_LOST = (job(10, 'success',   3,  'r1', 'scope'),
            job(20, 'cancelled', 12, 'r2', 'cancelled with steps', annotation=NOT_ACQUIRED),
            job(21, 'failure',   0,  'r3', 'a runner, no steps',   annotation=NOT_ACQUIRED),
            job(22, 'cancelled', 3,  None, 'steps, no runner',     annotation=NOT_ACQUIRED),
            job(23, 'skipped',   0,  None, 'skipped',              annotation=NOT_ACQUIRED),
            job(24, 'cancelled', 0,  None, 'no annotation'),
            job(25, 'cancelled', 0,  None, 'another annotation',   annotation='The operation was canceled.'),
            job(40, 'failure',   5,  'r4', 'Every job ran'))
ALL_SUCCESS = (job(10, 'success', 3,  'r1', 'scope'),
               job(20, 'success', 32, 'r2', 'coarse / macOS'))
NEWLINE_NAME = (job(20, 'cancelled', 0, None, 'coarse / macOS\n::error::forged', annotation=NOT_ACQUIRED),)


@dataclass(frozen=True)
class Outcome:
    """The outcome of a run of the script: its exit status, the lines of its
    standard output and of its standard error, and the lines in which the fake
    gh recorded the run's calls and the re-runs it asked for."""
    status:          int
    standard_output: list[str]
    standard_error:  list[str]
    calls:           list[str]
    reruns:          list[str]

    @property
    def every_line(self):
        """The lines of standard output, then those of standard error."""
        return self.standard_output + self.standard_error


def lines_of(text):
    """Return the lines of `text`, each ended by an LF, or by the end of
    `text`.

    str.splitlines would also split at a CR, a VT, an FF, \\x1c to \\x1e, \\x85
    and the Unicode separators, and so split a logged name that grep, and
    GitHub's log, read as one line."""
    lines = text.split('\n')
    return lines[:-1] if lines[-1] == '' else lines


def any_line_starts_with(lines, prefix):
    """Return whether one of `lines` starts with `prefix`."""
    return any(line.startswith(prefix) for line in lines)


def lines_recorded_in(file):
    """Return the lines the fake gh appended to `file`, none where it wrote no
    such file."""
    return lines_of(file.read_text(encoding='utf-8')) if file.exists() else []


def write_json(file, value):
    """Write `value` to `file` as JSON."""
    file.write_text(json.dumps(value), encoding='utf-8', newline='\n')


def outcome_of_script(script_directory, directory, arguments, gh_repo):
    """Return the outcome of the script given `arguments` and, where `gh_repo`
    is not None, $GH_REPO, run from `directory`, with the fake gh serving what
    `directory` holds. Kill a run that outlives DEADLINE_SECONDS, with every
    process it started, and raise subprocess.TimeoutExpired."""
    environment = ({name: value for name, value in os.environ.items() if name != 'GH_REPO'}
                   | {'FAKE': str(directory), 'PATH': f'{script_directory / "bin"}{os.pathsep}{os.environ["PATH"]}'}
                   | ({} if gh_repo is None else {'GH_REPO': gh_repo}))
    with subprocess.Popen(['bash', str(script_directory / 'rerun_unacquired_job.sh'), *arguments], cwd=directory,
                          env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          start_new_session=True) as process:
        try:
            output, errors = process.communicate(timeout=DEADLINE_SECONDS)
        finally:
            # The script's processes share its session's group. Killing the
            # group before Popen's exit reaps the script keeps the group's id
            # from passing to another process.
            if process.returncode is None:
                with contextlib.suppress(ProcessLookupError, PermissionError):
                    os.killpg(process.pid, signal.SIGKILL)
    return Outcome(process.returncode, lines_of(output.decode('utf-8')), lines_of(errors.decode('utf-8')),
                   lines_recorded_in(directory / 'calls'), lines_recorded_in(directory / 'reruns'))


def outcome_of_attempt(script_directory, directory, jobs, *, attempt=1, every_attempt_jobs=None, run=None,
                       runs=None, runs_after_jobs=None, files=None):
    """Return the outcome of the script given attempt `attempt` of run RUN_ID,
    by default the first, with the fake gh serving `jobs` as that attempt's
    and `every_attempt_jobs` as every attempt's, by default `jobs`.

    The run is `run`, by default a push to BRANCH whose attempt began at the
    earliest creation time of `jobs`. The workflow's and branch's runs are
    `runs`, by default the run alone, completed, and `runs_after_jobs` once
    the jobs are read. `files` maps the names of other files for the fake gh
    to their text."""
    attempt_jobs = tuple(listed_job | {'run_attempt': attempt} for listed_job in jobs)
    write_json(directory / 'jobs.json', attempt_jobs)
    write_json(directory / 'every_attempt_jobs.json',
               attempt_jobs if every_attempt_jobs is None else every_attempt_jobs)
    write_json(directory / 'run.json',
               THIS_RUN | {'run_started_at': min(listed_job['created_at'] for listed_job in jobs)}
               if run is None else run)
    write_json(directory / 'runs.json', [THIS_RUN] if runs is None else runs)
    if runs_after_jobs is not None:
        write_json(directory / 'runs_after_jobs.json', runs_after_jobs)
    for name, text in (files or {}).items():
        (directory / name).write_text(text, encoding='utf-8', newline='\n')
    return outcome_of_script(script_directory, directory, [str(RUN_ID), str(attempt)], REPOSITORY)


def rerun_request_path_of(job_id):
    """Return the path of the re-run of job `job_id`."""
    return f'repos/{REPOSITORY}/actions/jobs/{job_id}/rerun'


@pytest.fixture(scope='module')
def script_directory(tmp_path_factory):
    """A directory holding a copy of the script, beside a copy of
    read_settled_jobs.sh whose wait is shrunk, and bin/gh, the fake gh."""
    directory = tmp_path_factory.mktemp('scripts')
    (directory / 'rerun_unacquired_job.sh').write_bytes(SCRIPT.read_bytes())
    reader = SETTLED_JOBS_READER.read_text(encoding='utf-8')
    assert reader.count(WAIT_LINE) == 1, f'read_settled_jobs.sh sets its wait other than by "{WAIT_LINE.strip()}"'
    shrunk = directory / 'read_settled_jobs.sh'
    shrunk.write_text(reader.replace(WAIT_LINE, SHRUNK_WAIT_LINE), encoding='utf-8', newline='\n')
    shrunk.chmod(0o755)
    gh = directory / 'bin' / 'gh'
    gh.parent.mkdir()
    gh.write_text(f'#!/bin/bash\nrun_id={RUN_ID}\n{FAKE_GH}', encoding='utf-8', newline='\n')
    gh.chmod(0o755)
    return directory


@pytest.fixture
def outcome_of(script_directory, tmp_path):
    """outcome_of_attempt, run from the test's own directory."""
    return functools.partial(outcome_of_attempt, script_directory, tmp_path)


@pytest.mark.parametrize('jobs, attempt, every_attempt_jobs, job_id', [
    pytest.param(LOST_COLUMN, 1, None, 20, id='a lost column'),
    pytest.param(LOST_ALL, 1, None, 10, id='scope and every job after it lost'),
    pytest.param(LOST_SCOPE_COLUMNS_RAN, 1, None, 10, id='scope lost, the columns run and failed'),
    pytest.param(LOST_AUDIT, 1, None, 30, id='a lost audit, in the other wording'),
    pytest.param(LOST_ALL[::-1], 1, None, 10, id='scope and every job after it lost, in reverse order'),
    pytest.param(SECOND_ATTEMPT, 1, None, 5, id="a second attempt's job re-run, lost again"),
    pytest.param(RUN_41874199305_ATTEMPT_1, 1, None, 126729866593,
                 id="run 41874199305's attempt 1, which lost two jobs"),
    pytest.param(RUN_41874199305_ATTEMPT_2, 2,
                 jobs_of_attempts(RUN_41874199305_ATTEMPT_1, RUN_41874199305_ATTEMPT_2), 126751480875,
                 id="run 41874199305's attempt 2, which copied a lost job"),
    pytest.param(FOUR_LOSSES_ATTEMPT_1, 1, None, 20, id='four lost jobs, in attempt 1'),
    pytest.param(FOUR_LOSSES_ATTEMPT_2, 2, jobs_of_attempts(FOUR_LOSSES_ATTEMPT_1, FOUR_LOSSES_ATTEMPT_2), 42,
                 id='four lost jobs, in attempt 2: the copy whose original has the lowest id'),
    pytest.param(FOUR_LOSSES_ATTEMPT_3, 3,
                 jobs_of_attempts(FOUR_LOSSES_ATTEMPT_1, FOUR_LOSSES_ATTEMPT_2, FOUR_LOSSES_ATTEMPT_3), 52,
                 id='four lost jobs, in attempt 3: the copy of a copy whose original has the lowest id'),
    pytest.param(SAME_SECOND_COPY_ATTEMPT_2, 2,
                 jobs_of_attempts(SAME_SECOND_COPY_ATTEMPT_1, SAME_SECOND_COPY_ATTEMPT_2), 30,
                 id='a copy made in the second its original completed'),
    pytest.param(CANCELLED_AT_START, 1, None, 20,
                 id='a lost job, beside a job that completed before its first attempt began'),
    pytest.param(CANCELLED_BEFORE_CREATION_ATTEMPT_1, 1, None, 20,
                 id='a lost job, beside a job of a first attempt that completed before its creation'),
    pytest.param(CANCELLED_BEFORE_CREATION_ATTEMPT_2, 2,
                 jobs_of_attempts(CANCELLED_BEFORE_CREATION_ATTEMPT_1, CANCELLED_BEFORE_CREATION_ATTEMPT_2), 40,
                 id='a lost job, beside a job of a second attempt that completed before its creation'),
    pytest.param(LOST_COLUMN, 1, tuple(listed_job | {'completed_at': None} for listed_job in LOST_COLUMN), 20,
                 id="a lost job of a first attempt, whose record among every attempt's has not settled"),
    pytest.param(LOST_COLUMN, 3, None, 20, id='a lost column at the attempt before the last'),
    pytest.param(NEWLINE_NAME, 1, None, 20, id='a lost job whose name holds a newline'),
])
def test_the_lost_job_whose_original_has_the_lowest_id_is_rerun(outcome_of, jobs, attempt, every_attempt_jobs,
                                                               job_id):
    """Exactly one re-run is asked for, of the lost job whose original has the
    lowest id, and the script succeeds."""
    outcome = outcome_of(jobs, attempt=attempt, every_attempt_jobs=every_attempt_jobs)
    assert (outcome.status, outcome.reruns) == (0, [rerun_request_path_of(job_id)])


@pytest.mark.parametrize('jobs, attempt, every_attempt_jobs', [
    pytest.param(LOSS_THEN_CANCELLATION_ATTEMPT_2, 2,
                 jobs_of_attempts(LOSS_THEN_CANCELLATION_ATTEMPT_1, LOSS_THEN_CANCELLATION_ATTEMPT_2),
                 id='a lost job re-run and cancelled in the second it was created'),
    pytest.param(LOSS_THEN_CANCELLATION_ATTEMPT_3, 3,
                 jobs_of_attempts(LOSS_THEN_CANCELLATION_ATTEMPT_1, LOSS_THEN_CANCELLATION_ATTEMPT_2,
                                  LOSS_THEN_CANCELLATION_ATTEMPT_3),
                 id='a copy of a lost job re-run and cancelled'),
    pytest.param(REAL_FAILURE, 1, None, id='a column that ran and failed'),
    pytest.param(NOT_LOST, 1, None, id='jobs lacking one of the marks of a lost job'),
    pytest.param(ALL_SUCCESS, 1, None, id='every job succeeded'),
])
def test_no_job_is_rerun_where_none_was_lost(outcome_of, jobs, attempt, every_attempt_jobs):
    """No re-run is asked for, the log says that no job lacked a runner, and
    the script succeeds."""
    outcome = outcome_of(jobs, attempt=attempt, every_attempt_jobs=every_attempt_jobs)
    assert (outcome.status, outcome.reruns) == (0, [])
    assert f'No job of run {RUN_ID} lacked a runner.' in outcome.standard_output


@pytest.mark.parametrize('jobs, attempt, every_attempt_jobs, name', [
    pytest.param(RUN_41874199305_ATTEMPT_2, 2, None, 'selftests / Script selftests · macOS',
                 id='a copy with no original'),
    pytest.param(TWO_ORIGINALS_ATTEMPT_2, 2, jobs_of_attempts(TWO_ORIGINALS_ATTEMPT_1, TWO_ORIGINALS_ATTEMPT_2), 'a',
                 id='a copy with two originals'),
    pytest.param(LOST_COLUMN, 2,
                 tuple(listed_job | {'run_attempt': 2, 'completed_at': None} for listed_job in LOST_COLUMN),
                 'coarse / macOS',
                 id="a lost job of a second attempt, whose record among every attempt's has not settled"),
])
def test_a_job_with_no_single_original_fails_the_script(outcome_of, jobs, attempt, every_attempt_jobs, name):
    """An error names the job, nothing is re-run, and the script fails."""
    outcome = outcome_of(jobs, attempt=attempt, every_attempt_jobs=every_attempt_jobs)
    assert (outcome.status != 0, outcome.reruns) == (True, [])
    assert any_line_starts_with(outcome.standard_output,
                                f'::error::Job {name} of run {RUN_ID} has no single original')


def test_the_lost_jobs_are_named_and_the_rerun_is_logged(outcome_of):
    """Each lost job is named on a line of its own, and so is the re-run."""
    outcome = outcome_of(LOST_COLUMN)
    assert '  coarse / macOS' in outcome.standard_output
    assert 'Re-running coarse / macOS, and the jobs that need it.' in outcome.standard_output


@pytest.mark.parametrize('attempt, jobs, every_attempt_jobs', [
    pytest.param(1, RUN_41874199305_ATTEMPT_1, None, id='attempt 1, which lost two jobs'),
    pytest.param(2, RUN_41874199305_ATTEMPT_2, jobs_of_attempts(RUN_41874199305_ATTEMPT_1, RUN_41874199305_ATTEMPT_2),
                 id='attempt 2, which copied the second'),
])
def test_a_lost_job_left_for_a_later_attempt_is_named(outcome_of, attempt, jobs, every_attempt_jobs):
    """Run 41874199305's lost job that is not re-run, or its copy, is named."""
    outcome = outcome_of(jobs, attempt=attempt, every_attempt_jobs=every_attempt_jobs)
    assert '  selftests / Script selftests · macOS' in outcome.standard_output


def test_every_page_of_the_jobs_and_of_the_runs_is_asked_for(outcome_of):
    """The jobs are read through read_settled_jobs.sh, every page of the run
    named, in $GH_REPO; so are the jobs of every attempt, and the runs."""
    calls = outcome_of(LOST_COLUMN).calls
    assert f'api repos/{REPOSITORY}/actions/runs/{RUN_ID}/jobs?per_page=100 --paginate --jq .jobs[]' in calls
    assert (f'api repos/{REPOSITORY}/actions/runs/{RUN_ID}/jobs?filter=all&per_page=100 --paginate --jq .jobs[]'
            in calls)
    assert any(re.search(rf'/workflows/{WORKFLOW_ID}/runs .* -F per_page=100 --paginate$', call) for call in calls)


def test_a_name_is_logged_on_one_line(outcome_of):
    """A newline in a lost job's name is logged as a space, so that the name
    forges no command."""
    outcome = outcome_of(NEWLINE_NAME)
    assert '  coarse / macOS ::error::forged' in outcome.standard_output
    assert not any_line_starts_with(outcome.every_line, '::error::')


def live_run_line(live_run_id):
    """Return the line that logs run `live_run_id` as live beside RUN_ID."""
    return f'Run {live_run_id}, of the same workflow and branch, is live. Run {RUN_ID} is not re-run.'


@pytest.mark.parametrize('runs, live_run_id', [
    pytest.param([workflow_run(NEWER_RUN_ID, 'in_progress'), THIS_RUN], NEWER_RUN_ID, id='a newer live run'),
    pytest.param([THIS_RUN, workflow_run(OLDER_RUN_ID, 'in_progress')], OLDER_RUN_ID, id='an older live run'),
    pytest.param([workflow_run(NEWER_RUN_ID, 'in_progress', event='workflow_dispatch'), THIS_RUN], NEWER_RUN_ID,
                 id='a live run of another event'),
    *(pytest.param([workflow_run(NEWER_RUN_ID, status), THIS_RUN], NEWER_RUN_ID, id=f'a run that is {status}')
      for status in ('queued', 'pending', 'waiting', 'requested')),
    pytest.param([workflow_run(NEWER_RUN_ID, 'queued', days=34.9), THIS_RUN], NEWER_RUN_ID,
                 id='a live run created 34.9 days ago'),
])
def test_no_job_is_rerun_beside_a_live_run(outcome_of, runs, live_run_id):
    """Beside a live run of the workflow and branch, no re-run is asked for,
    the log names the live run, and the script succeeds."""
    outcome = outcome_of(LOST_COLUMN, runs=runs)
    assert (outcome.status, outcome.reruns) == (0, [])
    assert live_run_line(live_run_id) in outcome.standard_output


@pytest.mark.parametrize('runs', [
    pytest.param([workflow_run(NEWER_RUN_ID, 'completed'), THIS_RUN], id='a newer run that has completed'),
    pytest.param([workflow_run(NEWER_RUN_ID, 'in_progress', workflow_id=WORKFLOW_ID + 1), THIS_RUN],
                 id='a live run of another workflow'),
    pytest.param([workflow_run(NEWER_RUN_ID, 'in_progress', branch=f'not-{BRANCH}'), THIS_RUN],
                 id='a live run of another branch'),
    pytest.param([workflow_run(NEWER_RUN_ID, 'queued', days=35.1), THIS_RUN], id='a run queued since 35.1 days ago'),
    pytest.param([workflow_run(RUN_ID, 'in_progress')], id='the run itself, listed as live'),
])
def test_a_run_that_is_not_another_live_one_stops_no_rerun(outcome_of, runs):
    """The lost column is re-run beside the runs, and the script succeeds."""
    outcome = outcome_of(LOST_COLUMN, runs=runs)
    assert (outcome.status, outcome.reruns) == (0, [rerun_request_path_of(20)])


def test_no_job_is_read_beside_a_run_live_at_the_start(outcome_of):
    """The script looks for a live run before it reads a job."""
    outcome = outcome_of(LOST_COLUMN, runs=[workflow_run(NEWER_RUN_ID, 'in_progress'), THIS_RUN])
    assert live_run_line(NEWER_RUN_ID) in outcome.standard_output
    assert not any('/jobs' in call for call in outcome.calls)


def test_a_run_begun_while_the_jobs_were_read_stops_the_rerun(outcome_of):
    """No re-run is asked for, a notice names the live run, and the lost job
    left alone is named."""
    outcome = outcome_of(LOST_COLUMN, runs_after_jobs=[workflow_run(NEWER_RUN_ID, 'queued'), THIS_RUN])
    assert (outcome.status, outcome.reruns) == (0, [])
    assert f'::notice::{live_run_line(NEWER_RUN_ID)}' in outcome.standard_output
    assert '  coarse / macOS' in outcome.standard_output


@pytest.mark.parametrize('run, runs, files', [
    pytest.param(None, [workflow_run(NEWER_RUN_ID, 'completed')], {},
                 id='a list of the runs that lacks the run itself'),
    pytest.param(None, None, {'runs_empty': ''}, id='an empty list of the runs'),
    pytest.param(None, None, {'runs_malformed': ''}, id='a malformed list of the runs'),
    pytest.param(None, None, {'runs_fails': ''}, id='a list of the runs that cannot be read'),
    pytest.param(None, None, {'runs_fails': '403'}, id='a list of the runs that is forbidden'),
    *(pytest.param(THIS_RUN | {member: None}, None, {}, id=f'a run with no {member}')
      for member in ('workflow_id', 'head_branch')),
])
def test_the_script_fails_without_a_list_of_the_runs_that_holds_the_run(outcome_of, run, runs, files):
    """An error says that no list of the runs could be read, nothing is
    re-run, and the script fails."""
    outcome = outcome_of(LOST_COLUMN, run=run, runs=runs, files=files)
    assert (outcome.status != 0, outcome.reruns) == (True, [])
    assert any_line_starts_with(outcome.standard_output, '::error::No list of the runs ')


@pytest.mark.parametrize('attempt', [pytest.param(4, id='the last attempt allowed'),
                                     pytest.param(5, id='past the last attempt allowed')])
def test_no_job_is_rerun_from_the_last_attempt_allowed(outcome_of, attempt):
    """No re-run is asked for, a warning says why, and the script succeeds."""
    outcome = outcome_of(LOST_COLUMN, attempt=attempt)
    assert (outcome.status, outcome.reruns) == (0, [])
    assert any_line_starts_with(outcome.standard_output, f'::warning::Run {RUN_ID} has had {attempt} attempts')


def test_an_attempt_before_the_last_does_not_warn(outcome_of):
    """Attempt 3 asks for the re-run, and gives no warning."""
    outcome = outcome_of(LOST_COLUMN, attempt=3)
    assert outcome.reruns == [rerun_request_path_of(20)]
    assert not any('::warning::' in line for line in outcome.every_line)


# Each read that fails stops the script, so that it is the last call made.
@pytest.mark.parametrize('call, last_call', [
    pytest.param('run', f'api repos/{REPOSITORY}/actions/runs/{RUN_ID}', id='run'),
    pytest.param('jobs', f'api repos/{REPOSITORY}/actions/runs/{RUN_ID}/jobs?per_page=100 --paginate --jq .jobs[]',
                 id='jobs'),
    pytest.param('every_attempt_jobs',
                 f'api repos/{REPOSITORY}/actions/runs/{RUN_ID}/jobs?filter=all&per_page=100 --paginate --jq .jobs[]',
                 id='every_attempt_jobs'),
    pytest.param('annotations', f'api repos/{REPOSITORY}/check-runs/20/annotations --jq .[].message',
                 id='annotations'),
])
def test_a_failed_read_fails_the_script(outcome_of, call, last_call):
    """Nothing is re-run, the script fails, and the failed read is the last
    call it made."""
    outcome = outcome_of(LOST_COLUMN, files={f'{call}_fails': ''})
    assert (outcome.status != 0, outcome.reruns, outcome.calls[-1]) == (True, [], last_call)


def test_a_failed_read_of_every_attempts_jobs_leaves_no_job_without_an_original(outcome_of):
    """The script fails, and does not report the failure as a job with no
    original."""
    outcome = outcome_of(LOST_COLUMN, files={'every_attempt_jobs_fails': ''})
    assert outcome.status != 0
    assert not any_line_starts_with(outcome.every_line, '::error::Job ')


def test_a_failed_rerun_fails_the_script(outcome_of):
    """The script asks for the re-run, fails, and does not log the re-run as
    made."""
    outcome = outcome_of(LOST_COLUMN, files={'rerun_fails': ''})
    assert outcome.status != 0
    assert f'api -X POST {rerun_request_path_of(20)}' in outcome.calls
    assert not any_line_starts_with(outcome.every_line, 'Re-running')


@pytest.mark.parametrize('arguments, gh_repo', [
    pytest.param([str(RUN_ID)], REPOSITORY, id='one argument'),
    pytest.param([str(RUN_ID), '1', '1'], REPOSITORY, id='three arguments'),
    pytest.param(['seven', '1'], REPOSITORY, id='a run id not a number'),
    pytest.param([str(RUN_ID), '0'], REPOSITORY, id='an attempt of 0'),
    pytest.param([str(RUN_ID), '01'], REPOSITORY, id='a leading zero'),
    pytest.param([str(RUN_ID), '1'], None, id='an unset GH_REPO'),
    pytest.param([str(RUN_ID), '1'], '', id='an empty GH_REPO'),
])
def test_a_malformed_call_is_refused_before_anything_is_read(script_directory, tmp_path, arguments, gh_repo):
    """The script exits with status 2, with the usage on standard error alone,
    and calls no gh."""
    outcome = outcome_of_script(script_directory, tmp_path, arguments, gh_repo)
    assert (outcome.status, outcome.calls, outcome.standard_output) == (2, [], [])
    assert any_line_starts_with(outcome.standard_error, 'Usage: ')
