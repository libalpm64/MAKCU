import requests

class GithubAPI:
    """
    Handles a single API lookup to GitHub and caches the result.
    """
    API_URL = "https://api.github.com/repos/terrafirma2021/MAKCM_v2_files/contents"

    def __init__(self, token=None, logger=None):
        self.token = token
        self.logger = logger
        self.data = None

    def fetch(self):
        """
        Fetches the file list from GitHub and caches it.
        """
        headers = {"Authorization": f"token {self.token}"} if self.token else {}
        try:
            if self.logger:
                self.logger.terminal_print(f"[GithubAPI] Fetching from {self.API_URL}")
            response = requests.get(self.API_URL, headers=headers, timeout=10)
            response.raise_for_status()
            self.data = response.json()
        except Exception as e:
            if self.logger:
                self.logger.terminal_print(f"[GithubAPI] Failed to fetch files: {e}")
            self.data = []
        return self.data
